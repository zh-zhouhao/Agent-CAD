#include <pythonoda/storage/publish_copy.h>

#include <QDir>
#include <QFileInfo>
#include <QTemporaryDir>
#include <Windows.h>

namespace pythonoda::storage
{
void publishNewDrawing(const QString &destination, const DrawingStep &write, const DrawingStep &verify)
{
    const QFileInfo target(destination);
    if (destination.contains(QChar::Null) || target.suffix().compare(QStringLiteral("dwg"), Qt::CaseInsensitive) != 0 ||
        target.fileName().contains(QLatin1Char(':')) || !target.absoluteDir().exists())
        throw PublishError("Expected a .dwg path in an existing directory");
    if (target.exists())
        throw PublishError("Destination already exists", ERROR_FILE_EXISTS);

    // 让 SDK 只接触同卷的独立工作目录。失败时随作用域回收本次写入及 SDK 产生的辅助文件。
    QTemporaryDir staging(target.absoluteDir().filePath(QStringLiteral(".pythonoda-XXXXXX")));
    if (!staging.isValid())
        throw PublishError("Cannot create staging directory");

    const auto path = staging.filePath(QStringLiteral("drawing.dwg"));
    write(path);
    const QFileInfo staged(path);
    if (!staged.isFile() || staged.isSymLink() || staged.size() == 0)
        throw PublishError("Missing or empty DWG output");
    verify(path);

    const auto source = QDir::toNativeSeparators(path).toStdWString();
    const auto output = QDir::toNativeSeparators(target.absoluteFilePath()).toStdWString();
    // 在最后一步由文件系统拒绝重名，覆盖前置检查到发布之间的并发创建。
    if (!MoveFileExW(source.c_str(), output.c_str(), MOVEFILE_WRITE_THROUGH))
        throw PublishError("Cannot publish DWG without replacing an existing file", GetLastError());
}
} // namespace pythonoda::storage
