#include <QJsonArray>
#include <QJsonDocument>
#include <pythonoda/assistant/agent_protocol.h>
#include <stdexcept>

namespace pythonoda::assistant
{
QJsonObject request(const QString &model, const QString &task, Stage stage, const QJsonObject &summary)
{
    // 最多两次推理。第二次必须基于实际检查结果，不能由模型猜测异常孔或决定图元句柄。
    QString policy = "你是 CAD 制图助手。只输出 JSON 对象，只有 action 和 message 两个字符串字段。"
                     "message 用简短中文，不能声称已改图，不得返回代码或命令。任务不明确时用 answer 询问。";
    if (stage == Stage::Inspect)
        policy += "当前为读图阶段。需要检查、修正孔或生成孔位表时 action 为 check_holes，其他问题用 answer。"
                  "仅能回答模型空间类型数量或使用本地孔位工具。";
    else
        policy += "当前为孔位检查后的决策阶段。用户只要求检查或存在阻断时必须用 answer。"
                  "明确要求修改时可选 repair，单独制表选 table，修正并制表选 repair_table。"
                  "只能遵循面板已设规则，其他需求用 answer 说明限制。";
    QJsonObject input{{"task", task}, {"observation", summary}};
    QJsonArray messages{QJsonObject{{"role", "system"}, {"content", policy}},
                        QJsonObject{{"role", "user"}, {"content", QString::fromUtf8(QJsonDocument(input).toJson(QJsonDocument::Compact))}}};
    return {{"model", model}, {"messages", messages}, {"stream", false}, {"response_format", QJsonObject{{"type", "json_object"}}}};
}

Decision parse(Stage stage, const QByteArray &body)
{
    const auto choices = QJsonDocument::fromJson(body).object().value("choices").toArray();
    if (choices.size() != 1)
        throw std::runtime_error("模型回复缺少唯一的候选结果");
    const auto result = choices.first().toObject();
    const auto message = result.value("message").toObject();
    if (result.value("finish_reason").toString() != "stop" || !message.value("tool_calls").isUndefined() ||
        !message.value("function_call").isUndefined())
        throw std::runtime_error("模型未正常结束或请求了未授权工具");
    const auto content = QJsonDocument::fromJson(message.value("content").toString().toUtf8()).object();
    Decision decision{content.value("action").toString(), content.value("message").toString().trimmed()};
    auto &intent = decision.action;
    const bool allowed = intent == "answer" ||
                         (stage == Stage::Inspect ? intent == "check_holes" : (intent == "repair" || intent == "table" || intent == "repair_table"));
    if (!allowed || content.size() != 2 || decision.message.isEmpty() || decision.message.size() > 1200)
        throw std::runtime_error("模型返回了无效 JSON 或未开放的动作，已停止");
    return decision;
}
} // namespace pythonoda::assistant
