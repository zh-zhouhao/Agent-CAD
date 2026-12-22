#include <QHostAddress>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSslSocket>
#include <QTimer>
#include <agentcad/assistant/chat_client.h>
#include <stdexcept>

namespace agentcad::assistant
{
/// 判断地址是否符合网关 URL 的协议与地址约束。
/// @param url 待检查的 URL。
bool validEndpoint(const QUrl &url)
{
    return url.isValid() && !url.host().isEmpty() && url.userInfo().isEmpty() && !url.hasQuery() && !url.hasFragment() &&
           (url.scheme() == "https" || (url.scheme() == "http" && QHostAddress(url.host()).isLoopback()));
}

/// 解析网关地址，并为可识别的 API 根路径补全请求路径。
/// @param address 用户配置的地址文本。
QUrl resolveEndpoint(const QString &address)
{
    QUrl url(address.trimmed(), QUrl::StrictMode);
    if (!validEndpoint(url))
        return {};
    // 只补全可识别的 API 根路径，保留反向代理前缀和自定义完整路径。绝不试探其他服务器。
    auto path = url.path(QUrl::FullyEncoded);
    if (path.isEmpty() || path == "/")
        url.setPath("/v1/chat/completions");
    else if (path.endsWith("/v1") || path.endsWith("/v1/"))
    {
        if (path.endsWith('/'))
            path.chop(1);
        url.setPath(path + "/chat/completions", QUrl::StrictMode);
    }
    return url;
}

namespace
{
/// 从 Responses 的 SSE 响应中提取最终 response 对象。
/// @param body 流式响应正文。
QByteArray completedResponse(const QByteArray &body)
{
    for (const auto &line : body.split('\n'))
    {
        const auto trimmed = line.trimmed();
        if (!trimmed.startsWith("data:"))
            continue;
        const auto data = trimmed.mid(5).trimmed();
        if (data.isEmpty() || data == "[DONE]")
            continue;
        QJsonParseError parseError{};
        const auto document = QJsonDocument::fromJson(data, &parseError);
        if (parseError.error != QJsonParseError::NoError || !document.isObject())
            continue;
        const auto event = document.object();
        if (event.value("type").toString() == "response.completed")
            return QJsonDocument(event.value("response").toObject()).toJson(QJsonDocument::Compact);
    }
    return {};
}

/// 将 HTTP 状态或 Qt 网络错误转换成可显示的本地诊断。
/// @param status HTTP 状态码。
/// @param code Qt 网络错误码。
QString failure(int status, QNetworkReply::NetworkError code)
{
    // 服务器的错误原文有时包含密钥、地址和请求正文。只展示本地生成的分类与状态码。
    if (!status)
    {
        switch (code)
        {
        case QNetworkReply::SslHandshakeFailedError:
            return "TLS 握手失败，请检查证书和系统时间。";
        case QNetworkReply::HostNotFoundError:
            return "无法解析网关域名，请检查主机名和网络。";
        case QNetworkReply::ConnectionRefusedError:
            return "网关拒绝连接，请检查服务是否运行及端口。";
        default:
            return QString("无法连接网关（网络错误 %1），请检查网络和代理。").arg(int(code));
        }
    }
    const auto prefix = QString("HTTP %1 · ").arg(status);
    if (status >= 300 && status < 400)
        return prefix + "接口发生重定向，请填写最终 API 地址。";
    if (status == 401 || status == 403)
        return prefix + "鉴权失败，请检查 API 密钥及模型权限。";
    if (status == 404 || status == 405)
        return prefix + "接口或模型不存在，请核对请求路径和模型名。";
    if (status == 429)
        return prefix + "请求受限，请检查可用额度和频率限制。";
    if (status >= 500)
        return prefix + "网关或上游模型服务异常，请稍后重试。";
    return prefix + "请求失败，请检查网关协议、模型名和参数。";
}
} // namespace

/// 为客户端创建 Qt 网络访问管理器。
/// @param parent 接管客户端生命周期的 Qt 父对象。
ChatClient::ChatClient(QObject *parent) : QObject(parent), network_(new QNetworkAccessManager(this))
{
}

/// 解除回调并取消尚未完成的网关请求。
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

/// 发送单个 JSON 请求，对响应大小和等待时间设限，并回调结果。
/// @param connection 网关端点、密钥和模型配置。
/// @param payload 要发送的请求对象。
/// @param callback 接收正文或错误的完成回调。
void ChatClient::post(const Connection &connection, const QJsonObject &payload, Callback callback)
{
    cancel();
    const auto url = resolveEndpoint(connection.endpoint);
    const bool local = QHostAddress(url.host()).isLoopback();
    if (!validEndpoint(url))
        throw std::invalid_argument("请填完整 HTTPS 接口地址。仅回环 IP 可使用 HTTP，禁止在地址中携带凭据或查询串");
    if (connection.model.trimmed().isEmpty() || (!local && connection.key.isEmpty()) || connection.key.contains('\r') ||
        connection.key.contains('\n'))
        throw std::invalid_argument("请核对模型名和 API 密钥");
    if (url.scheme() == "https" && !QSslSocket::supportsSsl())
        throw std::runtime_error("当前 Qt 运行库无法加载 TLS，请检查本机运行库");
    const bool stream = payload.value("stream").toBool();
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    req.setRawHeader("Accept", stream ? "text/event-stream" : "application/json");
    // 请求可能带 API 密钥。由客户端处理重定向状态，避免把请求自动发往其他地址。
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
            // 接收过程中检查响应体大小，超过上限时标记原因并中止请求。
            [reply]
            {
                if (reply->bytesAvailable() > limit)
                {
                    reply->setProperty("oversize", true);
                    reply->abort();
                }
            });
    QTimer::singleShot(60000, reply,
                       // 超时后只中止尚未完成的网络请求，供完成处理报告具体原因。
                       [reply]
                       {
                           if (!reply->isFinished())
                           {
                               reply->setProperty("timeout", true);
                               reply->abort();
                           }
                       });
    connect(reply, &QNetworkReply::finished, this,
            // 请求结束时先确认仍是当前请求，再释放响应并把结果交回调用方。
            [this, reply, stream, callback = std::move(callback)]
            {
                if (reply != active_)
                    return;
                active_.clear();
                reply->deleteLater();
                const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                const auto body = reply->readAll();
                QString error;
                if (reply->property("timeout").toBool())
                    error = "请求超时，请检查网络或模型服务";
                else if (reply->property("oversize").toBool() || body.size() > limit)
                    error = "模型响应超过 256 KiB";
                else if (status != 200 || reply->error() != QNetworkReply::NoError)
                    error = failure(status, reply->error());
                QByteArray response = body;
                if (error.isEmpty() && stream && !body.trimmed().startsWith('{'))
                {
                    response = completedResponse(body);
                    if (response.isEmpty())
                        error = "流式模型响应未完成，请检查网关的 Responses SSE 支持。";
                }
                // 错误响应可能包含凭据或网关调试数据，不写日志、不回显原文。
                callback(error.isEmpty() ? response : QByteArray{}, error);
            });
}
} // namespace agentcad::assistant
