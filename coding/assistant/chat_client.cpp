#include <QHostAddress>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSslSocket>
#include <QTimer>
#include <pythonoda/assistant/chat_client.h>
#include <stdexcept>

namespace pythonoda::assistant
{
bool validEndpoint(const QUrl &url)
{
    return url.isValid() && !url.host().isEmpty() && url.userInfo().isEmpty() && !url.hasQuery() && !url.hasFragment() &&
           (url.scheme() == "https" || (url.scheme() == "http" && QHostAddress(url.host()).isLoopback()));
}

ChatClient::ChatClient(QObject *parent) : QObject(parent), network_(new QNetworkAccessManager(this))
{
}

void ChatClient::cancel()
{
    if (auto *reply = active_.data())
    {
        // abort 会触发 finished。先解除回调，避免已切换的文档收到旧请求。
        active_.clear();
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
    }
}

void ChatClient::post(const Connection &connection, const QJsonObject &payload, Callback callback)
{
    cancel();
    const QUrl url(connection.endpoint, QUrl::StrictMode);
    const bool local = QHostAddress(url.host()).isLoopback();
    if (!validEndpoint(url))
        throw std::invalid_argument("请填完整 HTTPS 接口地址。仅回环 IP 可使用 HTTP，禁止在地址中携带凭据或查询串");
    if (connection.model.trimmed().isEmpty() || (!local && connection.key.isEmpty()) || connection.key.contains('\r') ||
        connection.key.contains('\n'))
        throw std::invalid_argument("请核对模型名和 API 密钥");
    if (url.scheme() == "https" && !QSslSocket::supportsSsl())
        throw std::runtime_error("当前 Qt 运行库无法加载 TLS，请检查本机运行库");
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    req.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    req.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    if (!connection.key.isEmpty())
        req.setRawHeader("Authorization", "Bearer " + connection.key);
    auto *reply = network_->post(req, QJsonDocument(payload).toJson(QJsonDocument::Compact));
    active_ = reply;
    constexpr qint64 limit = 256 * 1024;
    reply->setReadBufferSize(limit + 1);
    connect(reply, &QNetworkReply::readyRead, this,
            [reply]
            {
                if (reply->bytesAvailable() > limit)
                {
                    reply->setProperty("oversize", true);
                    reply->abort();
                }
            });
    QTimer::singleShot(60000, reply,
                       [reply]
                       {
                           if (!reply->isFinished())
                           {
                               reply->setProperty("timeout", true);
                               reply->abort();
                           }
                       });
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, callback = std::move(callback)]
            {
                if (reply != active_)
                    return;
                active_.clear();
                reply->deleteLater();
                const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                QString error;
                if (reply->property("timeout").toBool())
                    error = "请求超时，请检查网络或模型服务";
                else if (reply->property("oversize").toBool() || reply->bytesAvailable() > limit)
                    error = "模型响应超过 256 KiB";
                else if (status != 200 || reply->error() != QNetworkReply::NoError)
                    error = QString("模型请求失败（HTTP %1，网络错误 %2）。请核对接口、密钥和模型名").arg(status).arg(int(reply->error()));
                // 错误响应可能包含凭据或网关调试数据，不写日志、不回显原文。
                callback(error.isEmpty() ? reply->readAll() : QByteArray{}, error);
            });
}
} // namespace pythonoda::assistant
