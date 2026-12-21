#include <QJsonArray>
#include <QJsonDocument>
#include <cmath>
#include <agentcad/assistant/agent_protocol.h>
#include <stdexcept>

namespace agentcad::assistant
{
/// 根据已解析的请求地址选择聊天或 Responses 协议。
/// @param url 网关的最终 URL。
Api apiForEndpoint(const QUrl &url)
{
    const auto path = url.adjusted(QUrl::StripTrailingSlash).path();
    return path.endsWith("/responses") ? Api::Responses : Api::ChatCompletions;
}

/// 按当前协议和工作阶段构造发送给模型的 JSON。
/// @param model 模型名称。
/// @param task 用户任务。
/// @param stage 对话、图纸分析或复核阶段。
/// @param summary 本地生成的摘要。
/// @param api 网关 API 类型。
/// @param recent 可发送的最近对话。
QJsonObject request(const QString &model, const QString &task, Stage stage, const QJsonObject &summary, Api api, const QJsonArray &recent)
{
    // 历史只含同一网关已经收到的任务与有限回复，不读取屏幕上的本地日志或几何明细。
    QString policy = "你是 " CAD_PRODUCT_NAME " 内的 CAD 助手。结合上下文，用用户的语言简洁回答。当前仅对话，不能访问或修改图纸。";
    QJsonObject turn{{"task", task}};
    if (!recent.isEmpty())
        turn["recent"] = recent;
    if (stage != Stage::Chat)
    {
        policy = "你是 " CAD_PRODUCT_NAME " 内的 CAD 助手。优先解决 task，recent 是之前几轮的参考，不重复执行旧任务。"
                 "普通技术问题、用法、Python 示例或闲聊请直接回答；追问时利用之前给出的信息。"
                 "只返回一个 JSON 对象，不加 Markdown 围栏。action 为动作，message 为简洁答复。"
                 "答疑或补问示例 {\"action\":\"answer\",\"message\":\"圆心在哪里？\"}。"
                 "用户只问方法或假设时用 answer。执行操作只能提出方案，宿主另行请求确认，不能宣称已写入。"
                 "缺参数只问缺少的部分，不猜数值。多项操作先澄清顺序。禁止返回工具调用或执行脚本。";
        if (stage == Stage::Inspect)
            policy += "observation 是本次统计。图纸具体参数由本地工具查询，不因缺少坐标而拒绝。"
                      "只有孔位规范检查、修孔或生成孔位表用 check_holes（无 args）。"
                      "以下动作必须增加一个 args 对象，所有坐标、尺寸及比例用 JSON 数字。"
                      "describe 查询：topic 为 drawing、layers、selection、object 或 circle。"
                      "只问某项时可加 field。drawing 支持圆数，单个对象支持半径、直径、圆心、面积、周长、长度、图层。"
                      "图纸数据须由本机工具回答，不凭统计推测尺寸。不支持的操作给出可行的手工步骤，不编造已执行的结果。"
                      "draw_circle 新画二维圆：x,y 和 radius 或 diameter，二选一，另可给 layer 字符串，默认 0 层。"
                      "draw_line 画直线、draw_rectangle 画矩形：x1,y1,x2,y2 两端点或对角点，可选 layer。"
                      "resize_circle 改已有圆：radius 新半径、diameter 新直径、factor 倍数、delta 半径增量四选一。"
                      "减半示例 {\"action\":\"resize_circle\",\"message\":\"请核对新半径\",\"args\":{\"factor\":0.5}}。"
                      "set_center 改已有圆心：x,y。move 移动或 copy 复制一份：dx,dy 相对位移。"
                      "set_layer 改层、create_layer 建层：layer 字符串。move、copy、set_layer 可加 target，"
                      "明确要求选中对象用 selected，圆用 circle，否则 auto。"
                      "本地自动定位选中对象、上次操作对象或唯一对象，无需提供句柄。一次只操作一个目标。";
        else
            policy += "已完成孔位检查。只要求检查或有阻断用 answer。要求修正选 repair，仅制表选 table，修正并制表选 repair_table。"
                      "只能遵循已选规则，不附加 args。";
        turn["observation"] = summary;
    }
    const auto input = stage == Stage::Chat && recent.isEmpty() ? task : QString::fromUtf8(QJsonDocument(turn).toJson(QJsonDocument::Compact));

    // 部分兼容网关不支持 response_format。结构化动作一律在本地验证，普通文本只能展示。
    if (api == Api::Responses)
    {
        // 兼容要求 Responses input 为消息数组的网关。每轮仍作为一个用户消息发送，
        // 具体的任务和本地摘要继续放在消息正文中，避免改变 Chat Completions 的内容协议。
        const QJsonArray inputItems{QJsonObject{{"role", "user"}, {"content", input}}};
        return {{"model", model}, {"instructions", policy}, {"input", inputItems}, {"stream", true}, {"store", false}};
    }
    QJsonArray messages{QJsonObject{{"role", "system"}, {"content", policy}}, QJsonObject{{"role", "user"}, {"content", input}}};
    return {{"model", model}, {"messages", messages}, {"stream", false}};
}

namespace
{
/// 验证二维圆参数并归一化为圆心与半径。
/// @param args 模型返回的圆参数。
QJsonObject circleArguments(const QJsonObject &args)
{
    // 只接收二维绝对坐标。直径在本地换算一次，画布与 Python 使用同一份半径。
    const bool diameter = args.contains("diameter");
    const auto size = args.value(diameter ? "diameter" : "radius");
    const auto x = args.value("x"), y = args.value("y");
    if (args.size() != (args.contains("layer") ? 4 : 3) || diameter == args.contains("radius") || !size.isDouble() || !x.isDouble() || !y.isDouble())
        throw std::runtime_error("绘圆需要数字坐标 x、y，以及半径 radius 或直径 diameter，请补全指令后重试。");
    const double radius = diameter ? size.toDouble() / 2 : size.toDouble();
    if (!std::isfinite(x.toDouble()) || !std::isfinite(y.toDouble()) || !std::isfinite(radius) || radius <= 0)
        throw std::runtime_error("绘圆坐标必须是有限数，半径必须大于零。");
    const auto layer = args.contains("layer") ? args.value("layer").toString() : QString("0");
    if (layer.isEmpty() || layer.size() > 255 || layer != layer.trimmed() || layer.toUtf8().contains('\0'))
        throw std::runtime_error("绘圆图层名无效，请核对名称。");
    return {{"x", x}, {"y", y}, {"radius", radius}, {"layer", layer}};
}

/// 按动作白名单验证并规范化操作参数。
/// @param action 动作名称。
/// @param args 需要校验的 JSON 参数。
QJsonObject toolArguments(const QString &action, QJsonObject args)
{
    if (action == "draw_circle")
        return circleArguments(args);
    const bool line = action == "draw_line" || action == "draw_rectangle";
    const bool offset = action == "move" || action == "copy";
    const bool resize = action == "resize_circle";
    const bool layer = action == "create_layer" || action == "set_layer";
    const bool center = action == "set_center";
    const bool query = action == "describe";
    if (!(line || offset || resize || layer || center || query))
        throw std::runtime_error("模型返回了未开放的动作，已停止。");

    // 白名单以外的字段一律拒绝，尤其不能由网关提供目标句柄或内部方案快照。
    auto fields = args;
    if (offset || action == "set_layer")
    {
        if (fields.contains("target"))
        {
            const auto target = fields.take("target").toString();
            if (target != "auto" && target != "circle" && target != "selected")
                throw std::runtime_error("目标范围不明确，请先选择一个对象。");
        }
    }
    if (layer || (line && fields.contains("layer")))
    {
        const auto name = fields.take("layer").toString();
        if (name.trimmed().isEmpty() || name.size() > 255 || name.contains(QChar::Null))
            throw std::runtime_error("图层名无效。");
    }
    if (query)
    {
        const auto topic = fields.take("topic").toString();
        if (topic != "drawing" && topic != "layers" && topic != "selection" && topic != "object" && topic != "circle")
            throw std::runtime_error("请说明要查看图纸、图层、选集还是对象。");
        if (fields.contains("field"))
        {
            const auto field = fields.take("field").toString();
            const bool measurement =
                field == "半径" || field == "直径" || field == "圆心" || field == "面积" || field == "周长" || field == "长度" || field == "图层";
            if (!(topic == "drawing" && field == "圆数") && !((topic == "object" || topic == "circle" || topic == "selection") && measurement))
                throw std::runtime_error("该查询范围不支持指定的测量项。");
        }
    }
    // 取出并检查一个要求为有限数值的工具参数。
    // 参数 key 为JSON 参数字段名。
    auto number = [&](const char *key)
    {
        const auto value = fields.take(key);
        if (!value.isDouble() || !std::isfinite(value.toDouble()))
            throw std::runtime_error("缺少有效的数值参数，请补充尺寸或坐标。");
    };
    if (resize)
    {
        if (fields.size() != 1)
            throw std::runtime_error("修改圆的尺寸时，请只给出一个尺寸或比例。");
        for (auto key : {"radius", "diameter", "factor", "delta"})
            if (fields.contains(key))
                number(key);
    }
    if (line)
        for (auto key : {"x1", "y1", "x2", "y2"})
            number(key);
    if (center || offset)
    {
        number(center ? "x" : "dx");
        number(center ? "y" : "dy");
    }
    if (!fields.isEmpty())
        throw std::runtime_error("模型返回了未开放的参数，已停止。");
    return args;
}

struct Reply
{
    QString text;
    bool complete;
};

/// 检测助手消息中是否含远程工具调用。
/// @param message 候选助手消息。
bool hasTools(const QJsonObject &message)
{
    const auto calls = message.value("tool_calls");
    const auto function = message.value("function_call");
    return (!calls.isUndefined() && !calls.isNull() && !(calls.isArray() && calls.toArray().isEmpty())) ||
           (!function.isUndefined() && !function.isNull());
}

/// 从文本或内容分段中提取可显示的文本。
/// @param content 回复的 content 值。
QString textParts(const QJsonValue &content)
{
    if (content.isString())
        return content.toString();
    QString text;
    for (const auto &value : content.toArray())
    {
        const auto part = value.toObject();
        const auto type = part.value("type").toString();
        if (type != "text" && type != "output_text")
            throw std::runtime_error("网关返回了非文本内容或拒绝回答，请检查模型支持的输出类型。");
        text += part.value("text").toString();
    }
    return text;
}

/// 从支持的网关响应格式提取回复文本和完成状态。
/// @param root 响应 JSON 根对象。
Reply extract(const QJsonObject &root)
{
    const auto error = root.value("error");
    if ((!error.isUndefined() && !error.isNull()) || root.value("success") == false)
        throw std::runtime_error("网关在 HTTP 200 中返回了错误，请核对模型权限、额度与接口协议。");
    if (root.contains("choices"))
    {
        const auto choices = root.value("choices").toArray();
        if (choices.isEmpty())
            throw std::runtime_error("网关未返回可用的 choices，请确认所选模型支持非流式聊天。");
        if (choices.size() != 1)
            throw std::runtime_error("网关返回多个候选，请设置为单个回复。");
        const auto result = choices.first().toObject();
        const auto message = result.value("message").toObject();
        const auto reason = result.value("finish_reason").toString();
        if (hasTools(message) || (!reason.isEmpty() && reason != "stop"))
            throw std::runtime_error("回复被截断、被过滤或包含未授权工具，已停止。");
        const auto role = message.value("role").toString();
        if (!role.isEmpty() && role != "assistant")
            throw std::runtime_error("网关返回了非助手消息，已停止。");
        return {textParts(message.value("content")), reason == "stop"};
    }

    const auto status = root.value("status").toString();
    if (!status.isEmpty() && status != "completed")
        throw std::runtime_error("网关未完成回答，请检查模型服务与输出长度限制。");
    if (root.contains("output"))
    {
        // Responses 可能先返回推理条目。只读取最终助手消息，忽略内部推理，拒绝工具调用。
        QString text;
        bool found = false;
        for (const auto &v : root.value("output").toArray())
        {
            const auto item = v.toObject();
            if (item.value("type") == "reasoning")
                continue;
            const auto state = item.value("status").toString();
            if (found || item.value("type") != "message" || item.value("role") != "assistant" || hasTools(item) ||
                (!state.isEmpty() && state != "completed"))
                throw std::runtime_error("Responses 返回了多条消息、未完成的消息或工具调用，已停止。");
            found = true;
            text = textParts(item.value("content"));
        }
        return {text, status == "completed"};
    }
    // 少数代理直接返回已提取的文本，缺少完成状态，一律按只读对话处理。
    if (root.value("output_text").isString())
        return {root.value("output_text").toString(), false};
    throw std::runtime_error("HTTP 200，但没有聊天回复。请核对接口路径，应指向 /v1/chat/completions 或 /v1/responses。");
}
} // namespace

/// 解析网关响应，并按当前阶段验证结构化动作。
/// @param stage 等待回复时的工作阶段。
/// @param body HTTP 响应正文。
Decision parse(Stage stage, const QByteArray &body)
{
    const auto bytes = body.trimmed();
    if (bytes.isEmpty())
        throw std::runtime_error("HTTP 200，但网关返回空内容，请检查服务配置。");
    if (bytes.startsWith('<'))
        throw std::runtime_error("HTTP 200，但收到网页内容。请检查 API 路径，避免使用登录页或控制台地址。");
    if (bytes.startsWith("data:") || bytes.startsWith("event:"))
        throw std::runtime_error("网关返回了流式事件，请确认网关支持 stream=false 的非流式响应。");
    const auto document = QJsonDocument::fromJson(bytes);
    if (!document.isObject())
        throw std::runtime_error("网关返回的内容不是有效 JSON 对象，请检查接口地址和响应格式。");

    const auto reply = extract(document.object());
    auto text = reply.text.trimmed();
    if (text.isEmpty())
        throw std::runtime_error("网关回复缺少可显示的文本，请检查模型输出和非流式设置。");
    if (text.size() > 32000)
        throw std::runtime_error("回复过长，请缩小提问范围。");
    // 只有当前阶段允许且已完整返回的结构化回复，才进入动作校验。
    if (stage == Stage::Chat || !reply.complete)
        return {"answer", text};

    const auto content = QJsonDocument::fromJson(text.toUtf8()).object();
    if (!content.contains("action"))
        return {"answer", text};
    Decision decision{content.value("action").toString(), content.value("message").toString().trimmed()};
    const auto &intent = decision.action;
    const bool tool = stage == Stage::Inspect && intent != "answer" && intent != "check_holes";
    const bool allowed = tool || intent == "answer" ||
                         (stage == Stage::Inspect ? intent == "check_holes" : (intent == "repair" || intent == "table" || intent == "repair_table"));
    if (!allowed || content.size() != (tool ? 3 : 2) || decision.message.isEmpty() || decision.message.size() > (intent == "answer" ? 32000 : 1200) ||
        (tool && !content.value("args").isObject()))
        throw std::runtime_error("模型返回了无效 JSON 或未开放的动作，已停止");
    if (tool)
        decision.arguments = toolArguments(intent, content.value("args").toObject());
    return decision;
}
} // namespace agentcad::assistant
