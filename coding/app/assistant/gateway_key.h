#pragma once
#include <QByteArray>
#include <QString>

namespace pythonoda
{
// 按工作区配置文件和实际请求地址隔离，只访问本程序自己的通用凭据。
class GatewayKey final
{
public:
    explicit GatewayKey(const QString &preferences);
    enum class State
    {
        Missing,
        Saved,
        Unavailable
    };

    State read(const QString &endpoint, QByteArray *key = nullptr) const;
    QString save(const QString &endpoint, QByteArray key) const;
    bool forget(const QString &endpoint) const;

private:
    QString target(const QString &endpoint) const;
    QByteArray profile_;
};
} // namespace pythonoda
