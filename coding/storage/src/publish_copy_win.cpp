#include <pythonoda/storage/publish_copy.h>

#include <QDir>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QUuid>
#include <Windows.h>

namespace pythonoda::storage
{
// 校验期间阻止新写入。允许系统在发布阶段切换文件名。
class PublicationGuard
{
public:
    static std::unique_ptr<DrawingSource> lock(const QString &path, FileFormat format)
    {
        auto result = DrawingSource::acquire(path, true, format);
        if (auto *failure = std::get_if<SourceFailure>(&result))
            throw PublishError("无法核实文件。文件被占用、缺失或格式异常，请检查后另存。", failure->nativeError);
        return std::move(std::get<0>(result));
    }
};

namespace
{
void flushStaged(const QString &path)
{
    // writeFile 成功只表明 SDK 的写入结束。先要求系统刷新暂存文件，失败时绝不进入替换步骤。
    const auto name = QDir::toNativeSeparators(path).toStdWString();
    const HANDLE file = CreateFileW(name.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        throw PublishError("无法独占暂存文件，已取消保存。", GetLastError());
    const DWORD error = FlushFileBuffers(file) ? ERROR_SUCCESS : GetLastError();
    CloseHandle(file);
    if (error != ERROR_SUCCESS)
        throw PublishError("暂存文件刷新失败，请检查剩余空间和磁盘状态。", error);
}

void checkLocalFile(const QString &path)
{
    const auto file = QDir::toNativeSeparators(path).toStdWString();
    wchar_t root[MAX_PATH]{}, fs[MAX_PATH]{};
    if (!GetVolumePathNameW(file.c_str(), root, MAX_PATH) || GetDriveTypeW(root) != DRIVE_FIXED ||
        !GetVolumeInformationW(root, nullptr, 0, nullptr, nullptr, nullptr, fs, MAX_PATH) || _wcsicmp(fs, L"NTFS") != 0)
        throw PublishError("连续保存仅支持本机固定 NTFS 磁盘，请另存为新图。");
    const auto attrs = GetFileAttributesW(file.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_REPARSE_POINT)))
        throw PublishError("目标为只读、链接或已不可用，请另存为新图。");
}

bool matches(const DrawingFingerprint &a, const DrawingFingerprint &b)
{
    return a.identity.volume == b.identity.volume && a.identity.index != 0 && a.identity.index == b.identity.index && a.identity.links == 1 &&
           b.identity.links == 1 && a.byteCount == b.byteCount && a.sha256 == b.sha256;
}

Publication publish(const QString &destination, const DrawingStep &write, const DrawingStep &verify, bool track, const DrawingFingerprint *baseline,
                    FileFormat format)
{
    const QFileInfo target(destination);
    // 调用方指定格式。用扩展名猜编码会让错误的写入器把私有工程发布成 DWG。
    const auto suffix = format == FileFormat::Dwg                                  ? QStringLiteral("dwg")
                        : format == FileFormat::Project                            ? QStringLiteral("agcad")
                        : target.suffix().compare("stp", Qt::CaseInsensitive) == 0 ? QStringLiteral("stp")
                                                                                   : QStringLiteral("step");
    if (destination.contains(QChar::Null) || target.suffix().compare(suffix, Qt::CaseInsensitive) != 0 ||
        target.fileName().contains(QLatin1Char(':')) || !target.absoluteDir().exists())
        throw PublishError("请在已有目录下选择与所选格式匹配的文件名。");
    if (!baseline && target.exists())
        throw PublishError("同名文件已存在，请选择新的文件名。", ERROR_FILE_EXISTS);
    if (baseline)
        checkLocalFile(target.absoluteFilePath());

    // 让 SDK 只接触同卷的独立工作目录。失败时随作用域回收本次写入及 SDK 产生的辅助文件。
    QTemporaryDir staging(target.absoluteDir().filePath(QStringLiteral(".agent-oda-XXXXXX")));
    if (!staging.isValid())
        throw PublishError("无法创建暂存目录，请检查写入权限和磁盘空间。");

    const auto path = staging.filePath(QStringLiteral("drawing.") + suffix);
    write(path);
    const QFileInfo staged(path);
    if (!staged.isFile() || staged.isSymLink() || staged.size() == 0)
        throw PublishError("未生成有效的文件。");
    flushStaged(path);
    auto guard = track ? PublicationGuard::lock(path, format) : nullptr;
    verify(path);
    Publication result;
    if (guard)
        result.baseline = guard->fingerprint();

    const auto source = QDir::toNativeSeparators(path).toStdWString();
    const auto output = QDir::toNativeSeparators(target.absoluteFilePath()).toStdWString();
    if (baseline)
    {
        // 暂存写入和重开可能耗时较长。紧贴替换操作重新取得目标身份，防止外部改写后继续保存。
        checkLocalFile(target.absoluteFilePath());
        const auto current = PublicationGuard::lock(target.absoluteFilePath(), format);
        if (!matches(current->fingerprint(), *baseline))
            throw PublishError("工作图已被外部修改、替换或具有硬链接。请另存为新图。");

        result.backup = target.absoluteFilePath() + "." + QUuid::createUuid().toString(QUuid::Id128) + ".bak";
        const auto backup = QDir::toNativeSeparators(result.backup).toStdWString();
        // ReplaceFileW 需要独占暂存文件。只放开暂存句柄，保留旧图的防写句柄。
        guard.reset();
        if (!ReplaceFileW(output.c_str(), source.c_str(), backup.c_str(), 0, nullptr, nullptr))
        {
            const auto code = GetLastError();
            // 系统有可能已移动旧文件。绝不在返回值不明时自动重试或清除暂存区。
            staging.setAutoRemove(false);
            throw PublishError(QString("替换失败 (Windows %1)。请检查工作图、备份 %2 和暂存图 %3，另存到新路径。")
                                   .arg(code)
                                   .arg(result.backup, path)
                                   .toUtf8()
                                   .constData(),
                               code);
        }
        if (!matches(PublicationGuard::lock(result.backup, format)->fingerprint(), *baseline) ||
            !matches(PublicationGuard::lock(target.absoluteFilePath(), format)->fingerprint(), result.baseline))
            throw PublishError("发布后文件身份异常，保留 .bak，当前文档仍有未保存修改。请核对并另存。");
        return result;
    }
    // 在最后一步由文件系统拒绝重名，覆盖前置检查到发布之间的并发创建。
    if (!MoveFileExW(source.c_str(), output.c_str(), MOVEFILE_WRITE_THROUGH))
        throw PublishError("无法写入新文件，请检查是否有同名文件或目录权限不足。", GetLastError());
    return result;
}
} // namespace

void publishNewDrawing(const QString &destination, const DrawingStep &write, const DrawingStep &verify, FileFormat format)
{
    publish(destination, write, verify, false, nullptr, format);
}

Publication publishWorkingDrawing(const QString &destination, const DrawingStep &write, const DrawingStep &verify, const DrawingFingerprint *baseline,
                                  FileFormat format)
{
    return publish(destination, write, verify, true, baseline, format);
}
} // namespace pythonoda::storage
