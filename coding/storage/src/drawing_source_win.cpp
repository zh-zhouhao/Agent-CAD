#include <pythonoda/storage/drawing_source.h>

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <Windows.h>
#include <algorithm>

namespace pythonoda::storage
{
namespace
{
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

bool hasVersionTag(const QByteArray &tag, FileFormat format)
{
    if (format == FileFormat::Project)
        return tag == projectSignature;
    if (format == FileFormat::Step)
        return tag == "ISO-10";
    // 仅筛查 AC 加四位数字的候选文件，不在这里推断 SDK 支持的 DWG 年代。
    return tag.size() == 6 && tag.startsWith("AC") && std::all_of(tag.cbegin() + 2, tag.cend(), [](char c) { return c >= '0' && c <= '9'; });
}
} // namespace

DrawingSource::Result DrawingSource::open(const QString &path, FileFormat format)
{
    return acquire(path, false, format);
}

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

DrawingSource::~DrawingSource()
{
    if (handle_)
        CloseHandle(handle_);
}

const QString &DrawingSource::path() const noexcept
{
    return path_;
}

const DrawingFingerprint &DrawingSource::fingerprint() const noexcept
{
    return fingerprint_;
}
} // namespace pythonoda::storage
