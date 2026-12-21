#pragma once

#include <functional>
#include <agentcad/storage/drawing_source.h>
#include <stdexcept>

namespace agentcad::storage
{
class PublishError : public std::runtime_error
{
public:
    /// 构造带可选 Windows 原生错误码的发布异常。
    /// @param message 错误提示。
    /// @param systemCode 底层系统错误码。
    explicit PublishError(const char *message, unsigned long systemCode = 0) : std::runtime_error(message), systemCode(systemCode)
    {
    }

    const unsigned long systemCode;
};

using DrawingStep = std::function<void(const QString &)>;

// 发布新工程副本或 STEP 文件，禁止覆盖已有文件。写入和重开校验各自负责关闭所有文件句柄，任一阶段抛异常就取消发布。
/// 校验并发布新文件，最终落地时拒绝同名目标。
/// @param destination 新文件路径。
/// @param write 写入暂存文件的回调。
/// @param verify 重开校验回调。
/// @param format 发布格式。
void publishNewDrawing(const QString &destination, const DrawingStep &write, const DrawingStep &verify, FileFormat format = FileFormat::Project);

struct Publication
{
    DrawingFingerprint baseline;
    QString backup;
};

// 首次另存只允许创建新文件。后续保存必须带上同一会话取得的基线。
/// 发布工作图并返回新基线及可能产生的旧版备份。
/// @param destination 工作图路径。
/// @param write 写入暂存文件的回调。
/// @param verify 重开校验回调。
/// @param baseline 旧工作图指纹，首次另存时为空。
Publication publishWorkingDrawing(const QString &destination, const DrawingStep &write, const DrawingStep &verify, const DrawingFingerprint *baseline);
} // namespace agentcad::storage
