#include <QJsonDocument>
#include <agentcad/assistant/agent_runtime.h>
#include <algorithm>
#include <stdexcept>

namespace agentcad::assistant
{
namespace
{
using Kind = AgentEvent::Kind;

QJsonObject rejected(const QString &message)
{
    return {{"ok", false}, {"error", message}};
}

QJsonObject bounded(const QJsonObject &output)
{
    if (!output.value("ok").isBool())
        throw std::runtime_error("工具返回格式错误。");
    // 保留完整的 JSON 和 UTF-8 边界，禁止截取半段对象交给模型推测。
    if (QJsonDocument(output).toJson(QJsonDocument::Compact).size() > 12000)
        return rejected("结果过大，请缩小选集或仅查询一个属性。");
    return output;
}
} // namespace

void AgentRuntime::notify(Kind kind, const QString &text, const QString &tool, bool important)
{
    if (event)
        event({kind, text, tool, important});
}

void AgentRuntime::start(const Connection &connection, const QString &instructions, QJsonArray history, ToolRegistry registry, ToolExecutor executor,
                         int maxTurns)
{
    cancel();
    connection_ = connection;
    api_ = apiForEndpoint(resolveEndpoint(connection.endpoint));
    instructions_ = instructions;
    registry_ = std::move(registry);
    executor_ = std::move(executor);
    history_ = std::move(history);
    turns_ = 0;
    maxTurns_ = std::clamp(maxTurns, 1, 16);
    post();
}

void AgentRuntime::cancel()
{
    ++generation_;
    client_.cancel();
    connection_ = {};
    registry_ = {};
    executor_ = {};
    history_ = {};
    callIds_.clear();
    committed_.clear();
    pendingKey_.clear();
    pending_.clear();
    instructions_.clear();
}

void AgentRuntime::fail(const QString &message)
{
    cancel();
    notify(Kind::Failed, message);
}

void AgentRuntime::post()
{
    if (turns_ >= maxTurns_)
        return fail(QString("本次任务已达到 %1 轮请求上限，请缩小任务范围。").arg(maxTurns_));
    const auto generation = generation_;
    notify(Kind::Status, QString("模型分析中 · %1/%2").arg(++turns_).arg(maxTurns_));
    if (generation != generation_)
        return;
    try
    {
        const auto request = agentRequest(api_, connection_.model, instructions_, history_, registry_.definitions());
        if (QJsonDocument(request).toJson(QJsonDocument::Compact).size() > 256 * 1024)
            return fail("任务上下文过长，请拆分任务。");
        client_.post(connection_, request,
                     [this, generation](const QByteArray &body, const QString &error)
                     {
                         if (generation != generation_)
                             return;
                         if (!error.isEmpty())
                             return fail(error);
                         try
                         {
                             handle(parseModelTurn(api_, body));
                         }
                         catch (const std::exception &e)
                         {
                             if (generation == generation_)
                                 fail(QString::fromUtf8(e.what()).section('\n', 0, 0));
                         }
                     });
    }
    catch (const std::exception &e)
    {
        fail(QString::fromUtf8(e.what()));
    }
}

void AgentRuntime::handle(const ModelTurn &turn)
{
    if (turn.calls.isEmpty())
    {
        cancel();
        return notify(Kind::Completed, turn.text);
    }
    if (registry_.definitions().isEmpty())
        return fail("仅对话模式已禁止工具调用。");
    // 先验证整轮关联 ID。读操作可以并列，改图必须单独提出，避免未处理的调用跨越确认点。
    for (const auto &call : turn.calls)
    {
        if (callIds_.contains(call.id))
            return fail("网关重复使用了工具调用 ID，已停止。");
        callIds_.insert(call.id);
    }
    for (const auto &item : turn.continuation)
        history_.append(item);
    const auto generation = generation_;
    for (const auto &call : turn.calls)
    {
        const auto *definition = registry_.find(call.name);
        const auto key = call.name.toUtf8() + ':' + QJsonDocument(call.arguments).toJson(QJsonDocument::Compact);
        ToolExecution result;
        const bool plan = definition && definition->requiresConfirmation;
        if (!definition)
            result.output = rejected("该工具未开放，请从本轮工具列表中选择。");
        else if (plan && turn.calls.size() != 1)
            result.output = rejected("请先处理查询结果，再单独提出一个修改方案。");
        else if (plan && committed_.contains(key))
            result.output = rejected("此方案刚刚已提交，请核查结果，不要重复提交。");
        else
        {
            notify(Kind::Status, "正在调用 " + call.name);
            if (generation != generation_)
                return;
            // 工具可能同步触发宿主刷新和取消。调用副本，失效后停止处理后续工具。
            const auto execute = executor_;
            result = execute(call.name, call.arguments);
            if (generation != generation_)
                return;
        }
        if (result.pending)
        {
            if (!plan || !result.output.value("ok").toBool() || result.detail.isEmpty())
                return fail("工具未获准生成方案或缺少预览。");
            pending_ = call.id;
            pendingKey_ = key;
            return notify(Kind::ConfirmationRequired, result.detail, call.name);
        }
        history_.append(toolResponse(api_, call.id, bounded(result.output)));
        notify(Kind::ToolFinished, result.detail.isEmpty() ? result.output.value("error").toString() : result.detail,
               definition ? call.name : "未开放的工具", result.important);
        if (generation != generation_)
            return;
    }
    post();
}

void AgentRuntime::resume(const QJsonObject &output)
{
    if (!awaitingConfirmation())
        return;
    committed_.insert(pendingKey_);
    history_.append(toolResponse(api_, pending_, bounded(output)));
    pending_.clear();
    pendingKey_.clear();
    if (turns_ == maxTurns_)
    {
        cancel();
        return notify(Kind::Completed, "已达到请求上限，以上为宿主复核结果。");
    }
    post();
}
} // namespace agentcad::assistant
