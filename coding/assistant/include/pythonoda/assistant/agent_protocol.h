#pragma once
#include <QJsonObject>

namespace pythonoda::assistant
{
enum class Stage
{
    Inspect,
    Review
};

struct Decision
{
    QString action;
    QString message;
};

QJsonObject request(const QString &model, const QString &task, Stage stage, const QJsonObject &summary);
Decision parse(Stage stage, const QByteArray &body);
} // namespace pythonoda::assistant
