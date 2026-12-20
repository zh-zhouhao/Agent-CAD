#pragma once
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QUrl>
#include <functional>
class QNetworkAccessManager;
class QNetworkReply;

namespace pythonoda::assistant
{
struct Connection
{
    QString endpoint;
    QString model;
    QByteArray key;
};

// 保存设置和发起请求必须走同一套校验，避免保存不可用或携带凭据的 URL。
bool validEndpoint(const QUrl &url);
QUrl resolveEndpoint(const QString &address);

class ChatClient final : public QObject
{
public:
    explicit ChatClient(QObject *parent);
    using Callback = std::function<void(const QByteArray &, const QString &)>;
    void post(const Connection &connection, const QJsonObject &payload, Callback callback);
    void cancel();

private:
    QNetworkAccessManager *network_;
    QPointer<QNetworkReply> active_;
};
} // namespace pythonoda::assistant
