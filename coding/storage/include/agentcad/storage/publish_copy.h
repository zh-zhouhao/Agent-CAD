#pragma once

#include <functional>
#include <agentcad/storage/drawing_source.h>
#include <stdexcept>

namespace agentcad::storage
{
class PublishError : public std::runtime_error
{
public:
    explicit PublishError(const char *message, unsigned long systemCode = 0) : std::runtime_error(message), systemCode(systemCode)
    {
    }

    const unsigned long systemCode;
};

using DrawingStep = std::function<void(const QString &)>;

// 只供“保存副本”使用。写入和重开校验各自负责关闭所有文件句柄，任一阶段抛异常就取消发布。
void publishNewDrawing(const QString &destination, const DrawingStep &write, const DrawingStep &verify, FileFormat format = FileFormat::Project);

struct Publication
{
    DrawingFingerprint baseline;
    QString backup;
};

// 首次另存只允许创建新文件。后续保存必须带上同一会话取得的基线。
Publication publishWorkingDrawing(const QString &destination, const DrawingStep &write, const DrawingStep &verify, const DrawingFingerprint *baseline,
                                  FileFormat format = FileFormat::Project);
} // namespace agentcad::storage
