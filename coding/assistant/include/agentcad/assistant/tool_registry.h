#pragma once
#include <agentcad/assistant/agent_protocol.h>

namespace agentcad::assistant
{
/// Agent 可用工具的集中注册表。
/// 注册表不依赖 CAD 文档，便于测试、替换工具实现和按会话裁剪能力。
class ToolRegistry final
{
public:
    /// 注册一个工具。名称重复或元数据不完整时抛出异常。
    void add(ToolDefinition definition);
    /// 返回指定工具定义，未找到时返回 nullptr。
    const ToolDefinition *find(const QString &name) const;
    /// 返回当前会话提供给模型的工具集合。
    const QVector<ToolDefinition> &definitions() const
    {
        return definitions_;
    }

private:
    QVector<ToolDefinition> definitions_;
};
} // namespace agentcad::assistant
