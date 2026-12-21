#pragma once

#include <QByteArray>
#include <QString>
#include <memory>
#include <variant>

namespace agentcad::storage
{
enum class FileFormat
{
    Project,
    Step
};
inline constexpr char projectSignature[] = "AGCAD1";

enum class SourceError
{
    InvalidPath,
    NotFound,
    InUse,
    AccessDenied,
    IoFailure,
    Truncated,
    InvalidSignature
};

struct SourceFailure
{
    SourceError code;
    quint32 nativeError = 0;
};

struct FileIdentity
{
    quint32 volume = 0;
    quint64 index = 0;
    quint32 links = 0;
};

struct DrawingFingerprint
{
    FileIdentity identity;
    QByteArray signature;
    qint64 byteCount;
    QByteArray sha256; // 32 字节原始摘要。只有输出 JSON 时才转为十六进制。
};

// 外部打开的文件只允许共享读取。文档另存或关闭时释放原件保护。
// 指纹只验证文件字节，模型空间和实体保真必须由读入工程后后单独核对。
class DrawingSource final
{
public:
    using Result = std::variant<std::unique_ptr<DrawingSource>, SourceFailure>;
    [[nodiscard]] static Result open(const QString &path, FileFormat format = FileFormat::Project);
    DrawingSource(const DrawingSource &) = delete;
    DrawingSource &operator=(const DrawingSource &) = delete;
    ~DrawingSource();

    [[nodiscard]] const QString &path() const noexcept;
    [[nodiscard]] const DrawingFingerprint &fingerprint() const noexcept;

private:
    friend class PublicationGuard;
    static Result acquire(const QString &path, bool allowRename, FileFormat format);
    DrawingSource() = default;
    void *handle_ = nullptr;
    QString path_;
    DrawingFingerprint fingerprint_{};
};
} // namespace agentcad::storage
