#pragma once

#include <QString>
#include <functional>
#include <stdexcept>

namespace pythonoda::storage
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
void publishNewDrawing(const QString &destination, const DrawingStep &write, const DrawingStep &verify);
} // namespace pythonoda::storage
