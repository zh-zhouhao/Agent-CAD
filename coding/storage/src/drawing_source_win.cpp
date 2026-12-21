#include <agentcad/storage/drawing_source.h>

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <Windows.h>
#include <algorithm>

namespace agentcad::storage
{
namespace
{
/// 把打开文件时的 Windows 错误转换成来源失败信息。
/// @param error 系统错误码。
SourceFailure nativeFailure(DWORD error)
{
    switch (error)
    {
    case ERROR_PATH_NOT_FOUND:
    case ERROR_FILE_NOT_FOUND:
        return {SourceError::NotFound, error};
    case ERROR_SHARING_VIOLATION:
    case ERROR_LOCK_VIOLATION:
        return {SourceError::InUse, error};
    case ERROR_ACCESS_DENIED:
        return {SourceError::AccessDenied, error};
    default:
        return {SourceError::IoFailure, error};
    }
}

/// 检查文件头是否符合声明的工程或 STEP 格式。
/// @param tag 文件起始字节。
/// @param format 预期文件格式。
bool hasVersionTag(const QByteArray &tag, FileFormat format)
{
    if (format == FileFormat::Project)
        return tag == projectSignature;
    // 在解析模型前先做文件头筛选。STEP 全文由 STEPControl_Reader 读取并校验。
    return format == FileFormat::Step && tag == "ISO-10";
}
} // namespace

/// 打开只读图纸并保留防写的文件句柄。
/// @param path 来源路径。
/// @param format 预期文件格式。
DrawingSource::Result DrawingSource::open(const QString &path, FileFormat format)
{
    return acquire(path, false, format);
}

/// 在同一系统句柄上读取文件并建立字节和身份指纹。
/// @param path 待读取文件路径。
/// @param allowRename 持有读取句柄期间是否允许改名。
/// @param format 预期文件格式。
DrawingSource::Result DrawingSource::acquire(const QString &path, bool allowRename, FileFormat format)
{
    if (path.isEmpty() || path.contains(QChar::Null))
        return SourceFailure{SourceError::InvalidPath};

    auto source = std::unique_ptr<DrawingSource>(new DrawingSource);
    source->path_ = QFileInfo(path).absoluteFilePath();
    const auto nativePath = QDir::toNativeSeparators(source->path_).toStdWString();

    // 在同一内核句柄上检查尺寸和读取内容。先查路径再重开会留下文件被替换的窗口。
    HANDLE handle = CreateFileW(nativePath.c_str(), GENERIC_READ, FILE_SHARE_READ | (allowRename ? FILE_SHARE_DELETE : 0), nullptr, OPEN_EXISTING,
                                FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (handle == INVALID_HANDLE_VALUE)
        return nativeFailure(GetLastError());
    source->handle_ = handle;
    if (GetFileType(handle) != FILE_TYPE_DISK)
        return SourceFailure{SourceError::InvalidPath};

    LARGE_INTEGER size{};
    if (!GetFileSizeEx(handle, &size))
        return nativeFailure(GetLastError());
    if (size.QuadPart <= 6)
        return SourceFailure{SourceError::Truncated};

    // 大图按固定大小分块，绝不按源文件尺寸分配整图缓冲。
    auto &result = source->fingerprint_;
    BY_HANDLE_FILE_INFORMATION info{};
    if (!GetFileInformationByHandle(handle, &info))
        return nativeFailure(GetLastError());
    result.identity = {info.dwVolumeSerialNumber, (quint64(info.nFileIndexHigh) << 32) | info.nFileIndexLow, info.nNumberOfLinks};
    QByteArray buffer(1024 * 1024, Qt::Uninitialized);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    while (result.byteCount < size.QuadPart)
    {
        const auto request = static_cast<DWORD>(std::min<qint64>(size.QuadPart - result.byteCount, buffer.size()));
        DWORD count = 0;
        if (!ReadFile(handle, buffer.data(), request, &count, nullptr))
            return nativeFailure(GetLastError());
        if (count == 0)
            return SourceFailure{SourceError::Truncated};

        if (result.signature.size() < 6)
        {
            result.signature.append(buffer.constData(), std::min(6 - result.signature.size(), static_cast<int>(count)));
            if (result.signature.size() == 6 && !hasVersionTag(result.signature, format))
                return SourceFailure{SourceError::InvalidSignature};
        }
        hash.addData(buffer.constData(), static_cast<int>(count));
        result.byteCount += count;
    }
    result.sha256 = hash.result();
    return source;
}

/// 释放文件句柄和随之持有的原件写入限制。
DrawingSource::~DrawingSource()
{
    if (handle_)
        CloseHandle(handle_);
}

/// 返回来源对象记录的图纸路径。
const QString &DrawingSource::path() const noexcept
{
    return path_;
}

/// 返回打开文件时取得的身份及字节指纹。
const DrawingFingerprint &DrawingSource::fingerprint() const noexcept
{
    return fingerprint_;
}
} // namespace agentcad::storage
