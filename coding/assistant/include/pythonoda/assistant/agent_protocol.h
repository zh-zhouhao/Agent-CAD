#pragma once
#include <QJsonObject>
#include <QUrl>

namespace pythonoda::assistant
{
enum class Api
{
    ChatCompletions,
    Responses
};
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
    // 仅绘圆动作携带本地校验、归一化后的参数，不透传模型提供的其他字段。
    QJsonObject arguments{};
};

QJsonObject request(const QString &model, const QString &task, Stage stage, const QJsonObject &summary, Api api = Api::ChatCompletions);
Decision parse(Stage stage, const QByteArray &body);
} // namespace pythonoda::assistant
