#include "assistant/workflow.h"
#include <QJsonDocument>

namespace pythonoda
{
AssistantWorkflow::AssistantWorkflow(ScriptController &scripts, std::function<Canvas *()> current) : scripts_(scripts), current_(std::move(current))
{
}

bool AssistantWorkflow::valid() const
{
    if (chatOnly_)
        return current_() == page_;
    return page_ && current_() == page_ && page_->session.revision() == revision_ && page_->session.selection() == selection_ &&
           !page_->session.busy() && !page_->drawingTool();
}

void AssistantWorkflow::publish(State state, const QString &text)
{
    state_ = state;
    if (notify)
        notify(state, text);
}

void AssistantWorkflow::finish(const QString &text)
{
    client_.cancel();
    if (page_ && circlePreview())
        page_->setAssistantCircle(std::nullopt);
    connection_ = {};
    pending_ = {};
    task_.clear();
    chatOnly_ = false;
    page_.clear();
    selection_.clear();
    publish(State::Idle, text);
}

void AssistantWorkflow::cancel(const QString &reason)
{
    if (state_ != State::Idle && state_ != State::Applying)
        finish(reason);
}

void AssistantWorkflow::sync()
{
    if ((state_ == State::Preview || state_ == State::Waiting) && !valid())
        finish("图纸、选集或命令状态已变化。请重新检查。");
}

QJsonObject AssistantWorkflow::tool(const std::string &name, const QJsonObject &args)
{
    if (!valid())
        throw std::runtime_error("图纸或选集已变化，请重新检查");
    const auto data = QString::fromUtf8(QJsonDocument(args).toJson(QJsonDocument::Compact));
    auto json = scripts_.execute(*page_, name, data);
    const auto out = QJsonDocument::fromJson(json.toUtf8()).object();
    if (!out.value("detail").isString())
        throw std::runtime_error("助手工具返回无效结果");
    return out;
}

void AssistantWorkflow::start(const QJsonObject &rule, const QString &task, const assistant::Connection *connection, const QString &localIntent,
                              bool chatOnly)
{
    cancel({});
    page_ = current_();
    task_ = task.trimmed();
    if (connection && (task_.isEmpty() || task_.size() > 2000))
        return finish("请输入 1 至 2000 个字符的任务");
    try
    {
        if (connection)
            connection_ = *connection;
        // 对话模式跳过 Python、图纸快照、知识库和方案预览，不携带其他任务的内容。
        if (chatOnly && connection)
        {
            chatOnly_ = true;
            return post(assistant::Stage::Chat, {});
        }
        if (!page_ || page_->drawingTool() || page_->session.busy())
            return finish("请先打开图纸并结束当前绘图命令");
        revision_ = page_->session.revision();
        selection_ = page_->session.selection();
        rule_ = rule;
        publish(State::Waiting, "01  读取当前图纸");
        const auto snapshot = tool("assistant_read");
        publish(State::Waiting, snapshot.value("detail").toString());
        if (!connection)
            return preview(localIntent);
        post(assistant::Stage::Inspect, snapshot.value("summary").toObject());
    }
    catch (const std::exception &error)
    {
        finish(QString::fromUtf8(error.what()));
    }
}

void AssistantWorkflow::post(assistant::Stage stage, const QJsonObject &summary)
{
    using namespace assistant;
    const auto api = apiForEndpoint(resolveEndpoint(connection_.endpoint));
    publish(State::Waiting, stage == Stage::Chat      ? "正在等待模型回复…"
                            : stage == Stage::Inspect ? "02  正在分析任务…"
                                                      : "04  正在根据检查结果拟定方案…");
    client_.post(connection_, request(connection_.model, task_, stage, summary, api),
                 [this, stage](const QByteArray &body, const QString &error)
                 {
                     if (!error.isEmpty())
                         return finish(error);
                     if (!valid())
                         return finish("目标图纸已变化，已忽略模型回复");
                     try
                     {
                         const auto decision = parse(stage, body);
                         if (decision.action == "answer")
                             return finish("模型回复\n" + decision.message + "\n\n本次只读，图纸未修改。");
                         // 画圆独立于孔位规则。参数明细由宿主重新生成，避免模型说明与实际写入不一致。
                         if (decision.action == "draw_circle")
                             return preview(decision.action, decision.arguments);
                         auto display = decision.message;
                         display.replace("\r", " ").replace("\n", " ");
                         publish(State::Waiting, "模型建议  ·  " + display);
                         if (stage == Stage::Inspect)
                         {
                             if (rule_.isEmpty())
                                 return finish("检查孔位需要知识库条目，请选择适用规则后重新发送。");
                             const auto report = tool("assistant_plan", {{"rule", rule_}, {"intent", "check"}});
                             const auto result = report.value("summary").toObject();
                             const auto detail = report.value("detail").toString();
                             if (result.value("blocked").toBool())
                                 return finish("03  本地检查\n" + detail + "\n有需要人工复核的项目，已停止。");
                             publish(State::Waiting, "03  本地检查\n" + detail);
                             post(Stage::Review, result);
                         }
                         else
                             preview(decision.action);
                     }
                     catch (const std::exception &ex)
                     {
                         finish(QString::fromUtf8(ex.what()));
                     }
                 });
}

void AssistantWorkflow::preview(const QString &intent, const QJsonObject &arguments)
{
    connection_ = {};
    const bool circle = intent == "draw_circle";
    pending_ = {{"intent", intent}};
    if (circle)
        pending_["args"] = arguments;
    else
        pending_["rule"] = rule_;
    const auto plan = tool("assistant_plan", pending_);
    const auto stamp = plan.value("stamp").toString();
    const auto detail = plan.value("detail").toString();
    if (stamp.isEmpty())
        return finish(detail + "\n图纸未修改。");
    pending_["stamp"] = stamp;
    if (circle)
    {
        page_->setAssistantCircle(Circle{{arguments["x"].toDouble(), arguments["y"].toDouble()}, arguments["radius"].toDouble()});
        return publish(State::Preview,
                       QString("03  绘圆预览  ·  %1\n%2\n\n绿色虚线为预览，图纸尚未修改。\n请核对参数后再确认执行。").arg(page_->title, detail));
    }
    publish(State::Preview, QString("待确认  ·  %1\n%2\n%3")
                                .arg(page_->title,
                                     intent == "table"    ? "只生成或更新孔位表"
                                     : intent == "repair" ? "只修正异常孔"
                                                          : "修正异常孔并生成或更新孔位表",
                                     detail));
}

void AssistantWorkflow::locateCircle()
{
    sync();
    if (circlePreview())
        page_->locateAssistantCircle();
}

void AssistantWorkflow::confirm()
{
    if (state_ != State::Preview)
        return;
    if (!valid())
        return finish("图纸或选集已变化，方案已失效");
    // 唯一的写入入口。先消费本次确认，防止双击或画布同步导致重复提交。
    if (circlePreview())
        page_->setAssistantCircle(std::nullopt);
    auto approved = std::move(pending_);
    publish(State::Applying, "正在执行并复核…");
    try
    {
        const auto result = tool("assistant_apply", approved);
        finish(result.value("detail").toString());
    }
    catch (const std::exception &error)
    {
        finish("未能提交本次操作。\n" + QString::fromUtf8(error.what()));
    }
}
} // namespace pythonoda
