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
    /// 打开只读图纸并保留防写的文件句柄。
    /// @param path 来源路径。
    /// @param format 预期文件格式。
    [[nodiscard]] static Result open(const QString &path, FileFormat format = FileFormat::Project);
    /// 禁止复制持有文件句柄的来源对象。
    /// 第 1 个参数为尝试复制的来源。
    DrawingSource(const DrawingSource &) = delete;
    /// 禁止复制赋值，确保原件保护句柄只有一个所有者。
    /// 第 1 个参数为尝试赋值的来源。
    DrawingSource &operator=(const DrawingSource &) = delete;
    /// 释放文件句柄和随之持有的原件写入限制。
    ~DrawingSource();

    /// 返回来源对象记录的图纸路径。
    [[nodiscard]] const QString &path() const noexcept;
    /// 返回打开文件时取得的身份及字节指纹。
    [[nodiscard]] const DrawingFingerprint &fingerprint() const noexcept;

private:
    friend class PublicationGuard;
    /// 在同一系统句柄上读取文件并建立字节和身份指纹。
    /// @param path 待读取文件路径。
    /// @param allowRename 持有读取句柄期间是否允许改名。
    /// @param format 预期文件格式。
    static Result acquire(const QString &path, bool allowRename, FileFormat format);
    /// 构造空来源记录，供获取文件时填充路径和指纹。
    DrawingSource() = default;
    void *handle_ = nullptr;
    QString path_;
    DrawingFingerprint fingerprint_{};
};
} // namespace agentcad::storage
