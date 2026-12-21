#include "assistant/workflow.h"
#include <QJsonDocument>

namespace agentcad
{
namespace
{
/// 从异常中提取首行诊断，供助手面板显示。
/// @param error 工作流捕获的异常。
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

/// 建立助手工作流与本地脚本、当前图纸查询的 连接。
/// @param scripts 执行本地工具的脚本控制器。
/// @param current 返回当前画布的回调。
AssistantWorkflow::AssistantWorkflow(ScriptController &scripts, std::function<Canvas *()> current) : scripts_(scripts), current_(std::move(current))
{
}

// 预览和异步回包都绑定开始时的图纸上下文，确认前重新核对版本、选集与操作状态。
/// 检查等待中的任务或待确认方案是否仍适用于当前图纸。
bool AssistantWorkflow::valid() const
{
    if (chatOnly_)
        return current_() == page_;
    return page_ && current_() == page_ && page_->session.revision() == revision_ && page_->session.selection() == selection_ &&
           !page_->session.busy() && !page_->drawingTool();
}

/// 更新工作流当前阶段并通知面板。
/// @param state 要进入的阶段。
/// @param text 展示给用户的说明。
void AssistantWorkflow::publish(State state, const QString &text)
{
    state_ = state;
    if (notify)
        notify(state, text);
}

/// 关闭本轮请求，移除预览并重置临时任务数据。
/// @param text 结束时显示的结果或原因。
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

/// 取消可中止的任务或方案。
/// @param reason 显示的取消原因。
void AssistantWorkflow::cancel(const QString &reason)
{
    if (state_ != State::Idle && state_ != State::Applying)
        finish(reason);
}

/// 清空跨轮对话、待补全草稿及最近对象上下文。
void AssistantWorkflow::resetConversation()
{
    cancel({});
    recent_ = {};
    draft_ = {};
    focus_.clear();
    contextPage_.clear();
}

/// 把本轮已发送任务与简短回复记录到有界对话历史。
/// @param response 可以保存为助手回复的摘要。
void AssistantWorkflow::remember(const QString &response)
{
    // 只有本轮实际发送过的输入才能再次发给网关。查询结果、图层、句柄和方案快照留在本机。
    if (!sent_)
        return;
    recent_.append(QJsonObject{{"user", task_}, {"assistant", response.left(1500)}});
    while (recent_.size() > 6)
        recent_.removeFirst();
}

/// 保存本地工具给出的焦点对象及其上下文版本。
/// @param result 本地工具结果。
void AssistantWorkflow::focus(const QJsonObject &result)
{
    focus_ = result.value("focus").toString();
    contextPage_ = page_;
    contextRevision_ = page_->session.revision();
}

/// 在文档、修订或选集变化时清理失效的对话上下文和方案。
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

/// 在绑定的图纸上执行本地助手动作并解析结果。
/// @param name 宿主 Python 动作名称。
/// @param args 传给工具的 JSON 参数。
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

/// 为当前孔位规则生成可显示的来源和公差摘要。
QString AssistantWorkflow::ruleSummary() const
{
    if (rule_.isEmpty())
        return {};
    return QString("%1  ·  %2  ·  Ø%3  ·  公差 %4\n")
        .arg(rule_.value("citation").toString(), rule_.value("scope") == "selection" ? "手选圆" : "图层“" + rule_.value("layer").toString() + "”")
        .arg(rule_.value("diameter").toDouble(), 0, 'g', 15)
        .arg(rule_.value("tolerance").toDouble(), 0, 'g', 15);
}

/// 捕获本轮图纸上下文，分派本地动作、模型对话或规则分析。
/// @param rule 当前选择的孔位规则。
/// @param task 用户任务。
/// @param connection 按需提供模型连接配置的回调。
/// @param localIntent 无模型时要执行的本地意图。
/// @param chatOnly 是否只进行对话。
/// @param authorized 是否授权向模型发送请求。
void AssistantWorkflow::start(const QJsonObject &rule, const QString &task, const ConnectionProvider &connection, const QString &localIntent,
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
        // 本机短句和未授权的请求均无需取出持久化的密钥。
        connection_ = connection();
        post(chatOnly_ ? assistant::Stage::Chat : assistant::Stage::Inspect, summary);
    }
    catch (const std::exception &error)
    {
        finish(diagnosis(error));
    }
}

/// 发送阶段性模型请求，并根据返回的意图继续本地处理。
/// @param stage 当前协议阶段。
/// @param summary 可向模型发送的规则或统计摘要。
void AssistantWorkflow::post(assistant::Stage stage, const QJsonObject &summary)
{
    using namespace assistant;
    const auto api = apiForEndpoint(resolveEndpoint(connection_.endpoint));
    publish(State::Waiting, stage == Stage::Review ? "正在分析孔位检查结果…" : "正在等待模型回复…");
    sent_ = true;
    client_.post(connection_, request(connection_.model, task_, stage, summary, api, recent_),
                 // 网关返回后先复查目标图版本，再按协议阶段形成答复、检查结果或待确认方案。
                 // 参数 body 为网关响应正文，error 为请求失败时的错误提示。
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

/// 把本地生成的几何方案转换成画布预览图元。
/// @param shape 含圆参数或多段线坐标的预览对象。
void AssistantWorkflow::showGeometry(const QJsonObject &shape)
{
    if (shape.isEmpty())
        return;
    // 把预览 JSON 中的二维坐标转换成绘图点，拒绝格式无效的输入。
    // 参数 value 为包含两个数值的 JSON 坐标。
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

/// 调用本地规划器，处理只读结果或保存待确认的方案。
/// @param intent 通过校验的操作意图。
/// @param arguments 本轮操作参数。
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
    // 本地规划器根据当前图纸计算结果，返回值决定展示只读信息还是等待确认。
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
    // 本地方案有 stamp 才等待确认。保存同一份参数供 assistant_apply 在提交时复核。
    pending_["stamp"] = stamp;
    showGeometry(plan.value("preview").toObject());
    if (holes)
        detail.prepend(intent == "table" ? "只生成或更新孔位表\n" : intent == "repair" ? "只修正异常孔\n" : "修正异常孔并生成或更新孔位表\n");
    publish(State::Preview, detail);
}

/// 在当前有效的方案上定位预览几何。
void AssistantWorkflow::locatePreview()
{
    sync();
    if (hasOverlay())
        page_->locateAssistantPreview();
}

/// 确认当前方案并调用本地应用入口完成图纸事务。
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
        // 复用预览时的参数和 stamp，让本地应用入口核对方案后在同一个事务内写图。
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
} // namespace agentcad
