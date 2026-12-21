#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QUrl>

namespace agentcad::assistant
{
enum class Api
{
    ChatCompletions,
    Responses
};
/// 根据已解析的请求地址选择聊天或 Responses 协议。
/// @param url 网关的最终 URL。
Api apiForEndpoint(const QUrl &url);

enum class Stage
{
    Chat,
    Inspect,
    Review
};

struct Decision
{
    QString action;
    QString message;
    // 模型只建议白名单参数。文档身份、选集和对象引用由宿主独立维护。
    QJsonObject arguments{};
};

/// 按当前协议和工作阶段构造发送给模型的 JSON。
/// @param model 模型名称。
/// @param task 用户任务。
/// @param stage 对话、图纸分析或复核阶段。
/// @param summary 本地生成的摘要。
/// @param api 网关 API 类型。
/// @param recent 可发送的最近对话。
QJsonObject request(const QString &model, const QString &task, Stage stage, const QJsonObject &summary, Api api = Api::ChatCompletions,
                    const QJsonArray &recent = {});
/// 解析网关响应，并按当前阶段验证结构化动作。
/// @param stage 等待回复时的工作阶段。
/// @param body HTTP 响应正文。
Decision parse(Stage stage, const QByteArray &body);
} // namespace agentcad::assistant
