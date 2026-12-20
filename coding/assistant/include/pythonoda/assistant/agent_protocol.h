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
};

QJsonObject request(const QString &model, const QString &task, Stage stage, const QJsonObject &summary, Api api = Api::ChatCompletions);
Decision parse(Stage stage, const QByteArray &body);
} // namespace pythonoda::assistant
