#include <agentcad/storage/publish_copy.h>

#include <QDir>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QUuid>
#include <Windows.h>

namespace agentcad::storage
{
// 校验期间阻止新写入。允许系统在发布阶段切换文件名。
class PublicationGuard
{
public:
    /// 获取发布流程中允许改名的防写读取句柄。
    /// @param path 需要保护的文件路径。
    /// @param format 预期文件格式。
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
/// 要求系统把暂存文件内容刷新到存储设备。
/// @param path 已关闭写入器的暂存文件路径。
void flushStaged(const QString &path)
{
    // 写入器关闭文件后要求系统刷新暂存数据，失败时绝不进入替换步骤。
    const auto name = QDir::toNativeSeparators(path).toStdWString();
    const HANDLE file = CreateFileW(name.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        throw PublishError("无法独占暂存文件，已取消保存。", GetLastError());
    const DWORD error = FlushFileBuffers(file) ? ERROR_SUCCESS : GetLastError();
    CloseHandle(file);
    if (error != ERROR_SUCCESS)
        throw PublishError("暂存文件刷新失败，请检查剩余空间和磁盘状态。", error);
}

/// 在替换前拒绝不可用、只读或链接目标。
/// @param path 待覆盖工作图路径。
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

/// 对比身份、链接数、文件长度和摘要，确认仍是同一份文件。
/// @param a 一侧文件指纹。
/// @param b 另一侧文件指纹。
bool matches(const DrawingFingerprint &a, const DrawingFingerprint &b)
{
    return a.identity.volume == b.identity.volume && a.identity.index != 0 && a.identity.index == b.identity.index && a.identity.links == 1 &&
           b.identity.links == 1 && a.byteCount == b.byteCount && a.sha256 == b.sha256;
}

/// 写入暂存文件、校验并根据基线发布新文件或替换工作图。
/// @param destination 目标路径。
/// @param write 暂存文件写入回调。
/// @param verify 暂存文件重开校验回调。
/// @param track 是否追踪新文件的指纹。
/// @param baseline 覆盖时必须匹配的旧文件指纹。
/// @param format 发布格式。
Publication publish(const QString &destination, const DrawingStep &write, const DrawingStep &verify, bool track, const DrawingFingerprint *baseline,
                    FileFormat format)
{
    const QFileInfo target(destination);
    // 以写入器声明的格式约束名称，避免把原生工程当作交换文件发布。
    const auto suffix = format == FileFormat::Project                            ? QStringLiteral("agcad")
                        : target.suffix().compare("stp", Qt::CaseInsensitive) == 0 ? QStringLiteral("stp")
                                                                                   : QStringLiteral("step");
    if (destination.contains(QChar::Null) || target.suffix().compare(suffix, Qt::CaseInsensitive) != 0 ||
        target.fileName().contains(QLatin1Char(':')) || !target.absoluteDir().exists())
        throw PublishError("请在已有目录下选择与所选格式匹配的文件名。");
    if (!baseline && target.exists())
        throw PublishError("同名文件已存在，请选择新的文件名。", ERROR_FILE_EXISTS);
    if (baseline)
        checkLocalFile(target.absoluteFilePath());

    // 在同卷独立目录写入并重开校验，失败时自动清理临时文件。
    QTemporaryDir staging(target.absoluteDir().filePath(QStringLiteral(".agent-cad-XXXXXX")));
    if (!staging.isValid())
        throw PublishError("无法创建暂存目录，请检查写入权限和磁盘空间。");

    const auto path = staging.filePath(QStringLiteral("drawing.") + suffix);
    write(path);
    const QFileInfo staged(path);
    if (!staged.isFile() || staged.isSymLink() || staged.size() == 0)
        throw PublishError("未生成有效的文件。");
    flushStaged(path);
    auto guard = track ? PublicationGuard::lock(path, format) : nullptr;
    // 写入器已关闭文件并刷新缓冲。重开校验成功之后才尝试把暂存图移动到目标路径。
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
        // 替换后再核对两端，确认备份对应旧基线，目标对应已验证的暂存文件。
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

/// 校验并发布新文件，最终落地时拒绝同名目标。
/// @param destination 新文件路径。
/// @param write 写入暂存文件的回调。
/// @param verify 重开校验回调。
/// @param format 发布格式。
void publishNewDrawing(const QString &destination, const DrawingStep &write, const DrawingStep &verify, FileFormat format)
{
    publish(destination, write, verify, false, nullptr, format);
}

/// 发布工作图并返回新基线及可能产生的旧版备份。
/// @param destination 工作图路径。
/// @param write 写入暂存文件的回调。
/// @param verify 重开校验回调。
/// @param baseline 旧工作图指纹，首次另存时为空。
Publication publishWorkingDrawing(const QString &destination, const DrawingStep &write, const DrawingStep &verify, const DrawingFingerprint *baseline)
{
    return publish(destination, write, verify, true, baseline, FileFormat::Project);
}
} // namespace agentcad::storage
