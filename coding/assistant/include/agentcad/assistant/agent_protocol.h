#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QUrl>
#include <QVector>

namespace agentcad::assistant
{
enum class Api
{
    ChatCompletions,
    Responses
};
Api apiForEndpoint(const QUrl &url);

struct ToolDefinition
{
    QString name;
    QString description;
    QJsonObject parameters;
    bool requiresConfirmation = false;
};

struct ToolCall
{
    QString id;
    QString name;
    QJsonObject arguments;
};

struct ModelTurn
{
    QString text;
    QVector<ToolCall> calls;
    // 仅同一任务内续传协议必需的助手项，不混入面板历史、凭据或本地方案。
    QJsonArray continuation;
};

QJsonObject agentRequest(Api api, const QString &model, const QString &instructions, const QJsonArray &history,
                         const QVector<ToolDefinition> &tools = {});
ModelTurn parseModelTurn(Api api, const QByteArray &body);
QJsonObject toolResponse(Api api, const QString &id, const QJsonObject &output);
} // namespace agentcad::assistant
