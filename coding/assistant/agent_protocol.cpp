#include <QJsonDocument>
#include <agentcad/assistant/agent_protocol.h>
#include <stdexcept>

namespace agentcad::assistant
{
Api apiForEndpoint(const QUrl &url)
{
    return url.adjusted(QUrl::StripTrailingSlash).path().endsWith("/responses") ? Api::Responses : Api::ChatCompletions;
}

QJsonObject agentRequest(Api api, const QString &model, const QString &instructions, const QJsonArray &history, const QVector<ToolDefinition> &tools)
{
    const bool responses = api == Api::Responses;
    QJsonObject payload{{"model", model}, {"stream", responses}};
    if (responses)
    {
        payload["instructions"] = instructions;
        payload["input"] = history;
        payload["store"] = false;
    }
    else
    {
        auto messages = history;
        messages.prepend(QJsonObject{{"role", "system"}, {"content", instructions}});
        payload["messages"] = messages;
    }
    if (!tools.isEmpty())
    {
        QJsonArray items;
        for (const auto &tool : tools)
        {
            QJsonObject function{{"name", tool.name}, {"description", tool.description}, {"parameters", tool.parameters}};
            if (responses)
            {
                // Responses 默认可能把可选字段提升为必填。实际校验由同源的宿主工具定义完成。
                function["type"] = "function";
                function["strict"] = false;
                items.append(function);
            }
            else
                items.append(QJsonObject{{"type", "function"}, {"function", function}});
        }
        payload["tools"] = items;
        payload["tool_choice"] = "auto";
        if (responses)
            payload["include"] = QJsonArray{"reasoning.encrypted_content"};
    }
    return payload;
}

QJsonObject toolResponse(Api api, const QString &id, const QJsonObject &output)
{
    const auto text = QString::fromUtf8(QJsonDocument(output).toJson(QJsonDocument::Compact));
    if (api == Api::Responses)
        return {{"type", "function_call_output"}, {"call_id", id}, {"output", text}};
    return {{"role", "tool"}, {"tool_call_id", id}, {"content", text}};
}

namespace
{
QString textParts(const QJsonValue &content)
{
    if (content.isString())
        return content.toString();
    QString text;
    for (const auto &value : content.toArray())
    {
        const auto part = value.toObject();
        if ((part.value("type") != "text" && part.value("type") != "output_text") || !part.value("text").isString())
            throw std::runtime_error("网关返回非文本内容或拒绝回答。");
        text += part.value("text").toString();
    }
    return text;
}

void addCall(ModelTurn &turn, const QString &id, const QJsonObject &function)
{
    const auto name = function.value("name").toString();
    const auto raw = function.value("arguments").toString().toUtf8();
    const auto args = QJsonDocument::fromJson(raw);
    if (id.trimmed().isEmpty() || id.size() > 256 || name.isEmpty() || name.size() > 64 || raw.size() > 8192 || !args.isObject())
        throw std::runtime_error("工具调用缺少有效 ID、名称或 JSON 对象参数。");
    for (const auto &previous : turn.calls)
        if (previous.id == id)
            throw std::runtime_error("模型重复使用了工具调用 ID。");
    if (turn.calls.size() >= 8)
        throw std::runtime_error("单轮工具调用超过 8 次。");
    turn.calls.append({id, name, args.object()});
}

ModelTurn chatTurn(const QJsonObject &root)
{
    const auto choices = root.value("choices").toArray();
    if (choices.size() != 1)
        throw std::runtime_error("网关返回的 choices 数量必须为 1。");
    const auto choice = choices.first().toObject();
    const auto message = choice.value("message").toObject();
    const auto reason = choice.value("finish_reason").toString();
    const auto calls = message.value("tool_calls");
    if ((message.contains("role") && message.value("role") != "assistant") ||
        (message.contains("function_call") && !message.value("function_call").isNull()) ||
        (message.contains("tool_calls") && !calls.isArray() && !calls.isNull()) || !message.value("refusal").toString().isEmpty())
        throw std::runtime_error("网关返回无效助手消息或拒绝回答。");
    ModelTurn turn;
    turn.text = textParts(message.value("content"));
    if (calls.toArray().isEmpty())
    {
        if (!reason.isEmpty() && reason != "stop")
            throw std::runtime_error("模型回复被截断、过滤或未完成。");
        return turn;
    }
    // 仅完整的原生函数调用可进入工具分派。正文里的 JSON 和代码永远只作文本。
    if (reason != "tool_calls")
        throw std::runtime_error("缺少完整的工具调用结束标记。");
    QJsonArray replay;
    for (const auto &item : calls.toArray())
    {
        const auto call = item.toObject();
        if (call.value("type") != "function")
            throw std::runtime_error("不支持该工具调用类型。");
        const auto function = call.value("function").toObject();
        addCall(turn, call.value("id").toString(), function);
        const QJsonObject fields{{"name", function.value("name")}, {"arguments", function.value("arguments")}};
        replay.append(QJsonObject{{"type", "function"}, {"id", call.value("id")}, {"function", fields}});
    }
    QJsonObject assistant{{"role", "assistant"}, {"content", turn.text}, {"tool_calls", replay}};
    // 部分推理网关要求同一工具循环原样返回此字段。仅在内存续传，不展示、不跨任务保存。
    if (message.value("reasoning_content").isString())
        assistant["reasoning_content"] = message.value("reasoning_content");
    turn.continuation.append(assistant);
    return turn;
}

ModelTurn responsesTurn(const QJsonObject &root)
{
    ModelTurn turn;
    for (const auto &value : root.value("output").toArray())
    {
        const auto item = value.toObject();
        const auto type = item.value("type");
        if (item.contains("status") && item.value("status") != "completed")
            throw std::runtime_error("Responses 消息未完成。");
        if (type == "reasoning")
        {
            // store=false 时保留同一网关的加密推理项，避免依赖服务端历史。
            if (item.value("encrypted_content").isString())
                turn.continuation.append(
                    QJsonObject{{"type", "reasoning"}, {"summary", QJsonArray{}}, {"encrypted_content", item.value("encrypted_content")}});
        }
        else if (type == "function_call" && root.value("status") == "completed")
        {
            addCall(turn, item.value("call_id").toString(), item);
            turn.continuation.append(QJsonObject{
                {"type", "function_call"}, {"name", item.value("name")}, {"arguments", item.value("arguments")}, {"call_id", item.value("call_id")}});
        }
        else if (type == "message" && item.value("role") == "assistant" && !item.contains("tool_calls"))
        {
            const auto text = textParts(item.value("content"));
            turn.text += text;
            if (!text.isEmpty())
                turn.continuation.append(QJsonObject{{"role", "assistant"}, {"content", text}});
        }
        else
            throw std::runtime_error("Responses 包含未知或未完成的输出项。");
    }
    return turn;
}
} // namespace

ModelTurn parseModelTurn(Api api, const QByteArray &body)
{
    const auto bytes = body.trimmed();
    if (bytes.isEmpty())
        throw std::runtime_error("HTTP 200，但网关返回空内容。");
    if (bytes.startsWith('<'))
        throw std::runtime_error("网关返回网页，请检查 API 路径。");
    if (bytes.startsWith("data:") || bytes.startsWith("event:"))
        throw std::runtime_error("收到意外的流式事件，请检查网关协议。");
    const auto document = QJsonDocument::fromJson(bytes);
    if (!document.isObject())
        throw std::runtime_error("模型回复不是有效的 JSON 对象。");
    const auto root = document.object();
    if ((root.contains("error") && !root.value("error").isNull()) || root.value("success") == false)
        throw std::runtime_error("网关在 HTTP 200 中返回错误，请检查权限、额度和工具调用支持。");
    if (root.contains("status") && root.value("status") != "completed")
        throw std::runtime_error("网关未完成回答。");
    ModelTurn turn;
    if (api == Api::ChatCompletions && root.contains("choices"))
        turn = chatTurn(root);
    else if (api == Api::Responses && root.value("output").isArray())
        turn = responsesTurn(root);
    else if (!root.contains("choices") && !root.contains("output") && root.value("output_text").isString())
        turn.text = root.value("output_text").toString();
    else
        throw std::runtime_error("回复与协议不匹配，请核对网关接口路径。");
    turn.text = turn.text.trimmed();
    if (turn.text.size() > 32000 || (turn.text.isEmpty() && turn.calls.isEmpty()))
        throw std::runtime_error("模型没有返回可用内容或回复过长。");
    return turn;
}
} // namespace agentcad::assistant
