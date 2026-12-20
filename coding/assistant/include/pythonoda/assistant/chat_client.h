#pragma once
#include <QJsonObject>
#include <QObject>
#include <QPointer>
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
