#pragma once
#include <QJsonArray>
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
    // 模型只建议白名单参数。文档身份、选集和对象引用由宿主独立维护。
    QJsonObject arguments{};
};

QJsonObject request(const QString &model, const QString &task, Stage stage, const QJsonObject &summary, Api api = Api::ChatCompletions,
                    const QJsonArray &recent = {});
Decision parse(Stage stage, const QByteArray &body);
} // namespace pythonoda::assistant
