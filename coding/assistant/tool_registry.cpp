#include <agentcad/assistant/tool_registry.h>
#include <stdexcept>

namespace agentcad::assistant
{
void ToolRegistry::add(ToolDefinition definition)
{
    if (definition.name.isEmpty() || definition.name.size() > 64 || definition.description.isEmpty() ||
        definition.parameters.value("type") != "object" || definition.parameters.value("additionalProperties") != false)
        throw std::invalid_argument("助手工具定义不完整");
    if (find(definition.name))
        throw std::invalid_argument(("助手工具重复注册 " + definition.name).toStdString());
    definitions_.push_back(std::move(definition));
}

const ToolDefinition *ToolRegistry::find(const QString &name) const
{
    for (const auto &definition : definitions_)
        if (definition.name == name)
            return &definition;
    return nullptr;
}
} // namespace agentcad::assistant
