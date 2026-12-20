#include <QJsonArray>
#include <QJsonDocument>
#include <cmath>
#include <pythonoda/assistant/agent_protocol.h>
#include <stdexcept>

namespace pythonoda::assistant
{
Api apiForEndpoint(const QUrl &url)
{
    const auto path = url.adjusted(QUrl::StripTrailingSlash).path();
    return path.endsWith("/responses") ? Api::Responses : Api::ChatCompletions;
}

QJsonObject request(const QString &model, const QString &task, Stage stage, const QJsonObject &summary, Api api)
{
    // 纯对话与连通性检查只包含用户问题，不附加图纸上下文，也不声明任何工具。
    QString policy = "你是 CAD 助手。请用用户的语言直接回答，当前只读，无法访问或修改图纸。";
    QString input = task;
    if (stage != Stage::Chat)
    {
        policy = "你是 CAD 制图助手。只输出一个 JSON 对象，不加 Markdown、代码或命令。"
                 "action 表示动作，message 是简短的中文说明，不得声称已改图。默认只有 action 和 message 两个字符串字段。"
                 "问候、普通对话或不支持的请求用 answer 回答，示例 {\"action\":\"answer\",\"message\":\"你好！\"}。";
        if (stage == Stage::Inspect)
            policy +=
                "可依据统计回答图纸问题。只有用户要求检查、修正孔或生成孔位表时用 check_holes。"
                "用户明确要求新画一个二维圆时，直接提出 draw_circle 方案，额外提供一个 args 对象。空白图也能画圆，宿主会在用户确认后建层并绘制。"
                "示例：在轮廓层以 (10,-20) 为圆心画半径 5 的圆，输出"
                "{\"action\":\"draw_circle\",\"message\":\"请核对圆心、尺寸和图层。\",\"args\":{\"x\":10,\"y\":-20,\"radius\":5,\"layer\":\"轮廓\"}}"
                "。"
                "x、y 是绝对坐标。用户给直径时用 diameter 替代 radius，直接填写原直径，二者只能给一个。"
                "坐标和尺寸用 JSON 数字，按图形单位。layer 是图层名字符串，未指定时用 \"0\"。"
                "只使用本次任务中的参数，缺少圆心或尺寸、有歧义或需多项操作时用 answer 请用户补全整条指令，禁止猜测。";
        else
            policy += "当前为孔位检查后的决策阶段。用户只要求检查或存在阻断时必须用 answer。"
                      "明确要求修改时可选 repair，单独制表选 table，修正并制表选 repair_table。"
                      "只能遵循面板已设规则，其他需求用 answer 说明限制。";
        input = QString::fromUtf8(QJsonDocument(QJsonObject{{"task", task}, {"observation", summary}}).toJson(QJsonDocument::Compact));
    }

    // 部分兼容网关不支持 response_format。结构化动作一律在本地验证，普通文本只能展示。
    if (api == Api::Responses)
        return {{"model", model}, {"instructions", policy}, {"input", input}, {"stream", false}, {"store", false}};
    QJsonArray messages{QJsonObject{{"role", "system"}, {"content", policy}}, QJsonObject{{"role", "user"}, {"content", input}}};
    return {{"model", model}, {"messages", messages}, {"stream", false}};
}

namespace
{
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

struct Reply
{
    QString text;
    bool complete;
};

bool hasTools(const QJsonObject &message)
{
    const auto calls = message.value("tool_calls");
    const auto function = message.value("function_call");
    return (!calls.isUndefined() && !calls.isNull() && !(calls.isArray() && calls.toArray().isEmpty())) ||
           (!function.isUndefined() && !function.isNull());
}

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
    if (stage == Stage::Chat || !reply.complete)
        return {"answer", text};

    const auto content = QJsonDocument::fromJson(text.toUtf8()).object();
    if (!content.contains("action"))
        return {"answer", text};
    Decision decision{content.value("action").toString(), content.value("message").toString().trimmed()};
    const auto &intent = decision.action;
    const bool circle = stage == Stage::Inspect && intent == "draw_circle";
    const bool allowed = circle || intent == "answer" ||
                         (stage == Stage::Inspect ? intent == "check_holes" : (intent == "repair" || intent == "table" || intent == "repair_table"));
    if (!allowed || content.size() != (circle ? 3 : 2) || decision.message.isEmpty() || decision.message.size() > (intent == "answer" ? 32000 : 1200))
        throw std::runtime_error("模型返回了无效 JSON 或未开放的动作，已停止");
    if (circle)
        decision.arguments = circleArguments(content.value("args").toObject());
    return decision;
}
} // namespace pythonoda::assistant
