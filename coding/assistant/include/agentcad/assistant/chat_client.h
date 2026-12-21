#pragma once
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QUrl>
#include <functional>
class QNetworkAccessManager;
class QNetworkReply;

namespace agentcad::assistant
{
struct Connection
{
    QString endpoint;
    QString model;
    QByteArray key;
};

// 保存设置和发起请求必须走同一套校验，避免保存不可用或携带凭据的 URL。
/// 判断地址是否符合网关 URL 的协议与地址约束。
/// @param url 待检查的 URL。
bool validEndpoint(const QUrl &url);
/// 解析网关地址，并为可识别的 API 根路径补全请求路径。
/// @param address 用户配置的地址文本。
QUrl resolveEndpoint(const QString &address);

class ChatClient final : public QObject
{
public:
    /// 为客户端创建 Qt 网络访问管理器。
    /// @param parent 接管客户端生命周期的 Qt 父对象。
    explicit ChatClient(QObject *parent);
    using Callback = std::function<void(const QByteArray &, const QString &)>;
    /// 发送单个 JSON 请求，对响应大小和等待时间设限，并回调结果。
    /// @param connection 网关端点、密钥和模型配置。
    /// @param payload 要发送的请求对象。
    /// @param callback 接收正文或错误的完成回调。
    void post(const Connection &connection, const QJsonObject &payload, Callback callback);
    /// 解除回调并取消尚未完成的网关请求。
    void cancel();

private:
    QNetworkAccessManager *network_;
    QPointer<QNetworkReply> active_;
};
} // namespace agentcad::assistant
