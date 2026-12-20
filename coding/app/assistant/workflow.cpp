#include "assistant/workflow.h"
#include <QJsonDocument>

namespace pythonoda
{
namespace
{
QString diagnosis(const std::exception &error)
{
    // pybind11 会附加内部 Python 栈和绝对路径。面板只显示首行的业务诊断。
    auto text = QString::fromUtf8(error.what()).section('\n', 0, 0).trimmed();
    for (const auto *prefix : {"ValueError: ", "RuntimeError: ", "ReferenceError: "})
        if (text.startsWith(prefix))
            return text.mid(int(qstrlen(prefix)));
    return text;
}
} // namespace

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
    if (page_ && overlay_)
        page_->setAssistantPreview();
    connection_ = {};
    pending_ = {};
    rule_ = {};
    checkDetail_.clear();
    task_.clear();
    chatOnly_ = sent_ = overlay_ = false;
    page_.clear();
    selection_.clear();
    publish(State::Idle, text);
}

void AssistantWorkflow::cancel(const QString &reason)
{
    if (state_ != State::Idle && state_ != State::Applying)
        finish(reason);
}

void AssistantWorkflow::resetConversation()
{
    cancel({});
    recent_ = {};
    draft_ = {};
    focus_.clear();
    contextPage_.clear();
}

void AssistantWorkflow::remember(const QString &response)
{
    // 只有本轮实际发送过的输入才能再次发给网关。查询结果、图层、句柄和方案快照留在本机。
    if (!sent_)
        return;
    recent_.append(QJsonObject{{"user", task_}, {"assistant", response.left(1500)}});
    while (recent_.size() > 6)
        recent_.removeFirst();
}

void AssistantWorkflow::focus(const QJsonObject &result)
{
    focus_ = result.value("focus").toString();
    contextPage_ = page_;
    contextRevision_ = page_->session.revision();
}

void AssistantWorkflow::sync()
{
    if (contextPage_ != current_() || !contextPage_ || contextPage_->session.revision() != contextRevision_)
    {
        focus_.clear();
        draft_ = {};
    }
    if ((state_ == State::Preview || state_ == State::Waiting) && !valid())
        finish("图纸、选集或命令状态已变化，请重试。");
}

QJsonObject AssistantWorkflow::tool(const std::string &name, const QJsonObject &args)
{
    if (!valid())
        throw std::runtime_error("图纸或选集已变化，请重新检查");
    const auto data = QString::fromUtf8(QJsonDocument(args).toJson(QJsonDocument::Compact));
    const auto json = scripts_.execute(*page_, name, data);
    const auto out = QJsonDocument::fromJson(json.toUtf8()).object();
    if (!out.value("detail").isString())
        throw std::runtime_error("助手工具返回无效结果");
    return out;
}

QString AssistantWorkflow::ruleSummary() const
{
    if (rule_.isEmpty())
        return {};
    return QString("%1  ·  %2  ·  Ø%3  ·  公差 %4\n")
        .arg(rule_.value("citation").toString(), rule_.value("scope") == "selection" ? "手选圆" : "图层“" + rule_.value("layer").toString() + "”")
        .arg(rule_.value("diameter").toDouble(), 0, 'g', 15)
        .arg(rule_.value("tolerance").toDouble(), 0, 'g', 15);
}

void AssistantWorkflow::start(const QJsonObject &rule, const QString &task, const assistant::Connection *connection, const QString &localIntent,
                              bool chatOnly, bool authorized)
{
    cancel({});
    sync();
    page_ = current_();
    task_ = task.trimmed();
    if (connection && (task_.isEmpty() || task_.size() > 2000))
        return finish("请输入 1 至 2000 个字符的任务。");
    try
    {
        if (connection && authorized)
            connection_ = *connection;
        chatOnly_ = connection && (chatOnly || !page_);
        QJsonObject summary;
        if (!chatOnly_)
        {
            if (!page_ || page_->drawingTool() || page_->session.busy())
                return finish("请先打开图纸并结束当前绘图命令。");
            revision_ = page_->session.revision();
            selection_ = page_->session.selection();
            rule_ = rule;
            publish(State::Waiting, "正在读取图纸…");
            // 草稿只交给本地解析器消费。每次对话只保留仍需追问的参数，不发给网关。
            const auto draft = draft_;
            draft_ = {};
            if (!connection)
                return preview(localIntent);
            const auto snapshot = tool("assistant_read", {{"task", task_}, {"draft", draft}});
            if (snapshot.contains("draft"))
            {
                draft_ = snapshot.value("draft").toObject();
                contextPage_ = page_;
                contextRevision_ = revision_;
                return finish(snapshot.value("detail").toString());
            }
            const auto intent = snapshot.value("intent").toString();
            if (!intent.isEmpty())
                return preview(intent, snapshot.value("args").toObject());
            summary = snapshot.value("summary").toObject();
            summary["has_focus"] = !focus_.isEmpty();
        }
        // 明确的本机操作无需网关。其余内容只有在用户授权后才可发送。
        if (!authorized)
        {
            finish("这个问题需要模型，请在设置中核对网关并授权后重试。");
            if (configure)
                configure();
            return;
        }
        post(chatOnly_ ? assistant::Stage::Chat : assistant::Stage::Inspect, summary);
    }
    catch (const std::exception &error)
    {
        finish(diagnosis(error));
    }
}

void AssistantWorkflow::post(assistant::Stage stage, const QJsonObject &summary)
{
    using namespace assistant;
    const auto api = apiForEndpoint(resolveEndpoint(connection_.endpoint));
    publish(State::Waiting, stage == Stage::Review ? "正在分析孔位检查结果…" : "正在等待模型回复…");
    sent_ = true;
    client_.post(connection_, request(connection_.model, task_, stage, summary, api, recent_),
                 [this, stage](const QByteArray &body, const QString &error)
                 {
                     if (!error.isEmpty())
                         return finish(checkDetail_ + error);
                     if (!valid())
                         return finish("目标图纸已变化，已忽略模型回复。");
                     try
                     {
                         const auto decision = parse(stage, body);
                         if (decision.action == "answer")
                         {
                             remember(decision.message);
                             return finish(checkDetail_ + decision.message);
                         }
                         if (decision.action != "check_holes")
                             return preview(decision.action, decision.arguments);
                         if (rule_.isEmpty())
                             return finish("请先在设置的“知识库与规则”中选择检查规则。");
                         const auto report = tool("assistant_plan", {{"rule", rule_}, {"intent", "check"}});
                         const auto result = report.value("summary").toObject();
                         checkDetail_ = ruleSummary() + report.value("detail").toString() + "\n";
                         if (result.value("blocked").toBool())
                             return finish(checkDetail_ + "存在需要人工复核的项目，已停止。");
                         post(Stage::Review, result);
                     }
                     catch (const std::exception &ex)
                     {
                         finish(checkDetail_ + diagnosis(ex));
                     }
                 });
}

void AssistantWorkflow::showGeometry(const QJsonObject &shape)
{
    if (shape.isEmpty())
        return;
    const auto point = [](const QJsonValue &value)
    {
        const auto xy = value.toArray();
        if (xy.size() != 2 || !xy.at(0).isDouble() || !xy.at(1).isDouble())
            throw std::runtime_error("预览坐标无效。");
        return Point3d{xy.at(0).toDouble(), xy.at(1).toDouble()};
    };
    if (shape.contains("center"))
        page_->setAssistantPreview(Circle{point(shape["center"]), shape["radius"].toDouble()}, {}, shape["original_radius"].toDouble());
    else
    {
        Polyline path;
        for (const auto &xy : shape["points"].toArray())
            path.points.push_back(point(xy));
        if (path.points.empty())
            throw std::runtime_error("预览轮廓为空。");
        path.closed = shape["closed"].toBool();
        page_->setAssistantPreview({}, std::move(path));
    }
    overlay_ = true;
}

void AssistantWorkflow::preview(const QString &intent, const QJsonObject &arguments)
{
    connection_ = {};
    const bool holes = intent == "check" || intent == "repair" || intent == "table" || intent == "repair_table";
    pending_ = {{"intent", intent}};
    if (holes)
    {
        if (rule_.isEmpty())
            return finish("请先在设置的“知识库与规则”中选择检查规则。");
        pending_["rule"] = rule_;
    }
    else
    {
        pending_["args"] = arguments;
        pending_["focus"] = focus_;
    }
    const auto plan = tool("assistant_plan", pending_);
    const auto stamp = plan.value("stamp").toString();
    auto detail = plan.value("detail").toString();
    if (holes)
        detail.prepend(ruleSummary());
    if (stamp.isEmpty())
    {
        if (plan.contains("focus"))
            focus(plan);
        remember("本地已完成查询或检查，没有写入图纸。");
        return finish(detail);
    }
    pending_["stamp"] = stamp;
    showGeometry(plan.value("preview").toObject());
    if (holes)
        detail.prepend(intent == "table" ? "只生成或更新孔位表\n" : intent == "repair" ? "只修正异常孔\n" : "修正异常孔并生成或更新孔位表\n");
    publish(State::Preview, detail);
}

void AssistantWorkflow::locatePreview()
{
    sync();
    if (hasOverlay())
        page_->locateAssistantPreview();
}

void AssistantWorkflow::confirm()
{
    if (state_ != State::Preview)
        return;
    if (!valid())
        return finish("图纸或选集已变化，方案已失效。");
    // 唯一的写入入口。先消费本次确认，防止双击或画布同步导致重复提交。
    if (overlay_)
        page_->setAssistantPreview();
    overlay_ = false;
    auto approved = std::move(pending_);
    publish(State::Applying, "正在执行并复核…");
    try
    {
        const auto result = tool("assistant_apply", approved);
        focus(result);
        remember("已确认并完成 " + approved.value("intent").toString());
        finish(result.value("detail").toString());
    }
    catch (const std::exception &error)
    {
        finish("未能提交本次操作。\n" + diagnosis(error));
    }
}
} // namespace pythonoda
