#pragma once
#include <QByteArray>
#include <QString>

namespace agentcad
{
// 按工作区配置文件和实际请求地址隔离，只访问本程序自己的通用凭据。
class GatewayKey final
{
public:
    /// 绑定 Windows 凭据查找所使用的工作区配置。
    /// @param preferences 工作区配置文件路径。
    explicit GatewayKey(const QString &preferences);
    enum class State
    {
        Missing,
        Saved,
        Unavailable
    };

    /// 查询当前端点的凭据状态，按需读取密钥。
    /// @param endpoint 待查询的网关地址。
    /// @param key 可选的密钥输出缓冲。
    State read(const QString &endpoint, QByteArray *key = nullptr) const;
    /// 校验并保存当前端点的密钥到系统凭据库。
    /// @param endpoint 密钥所属的网关地址。
    /// @param key 待写入的密钥字节。
    QString save(const QString &endpoint, QByteArray key) const;
    /// 删除当前端点对应的系统凭据。
    /// @param endpoint 要忘记密钥的网关地址。
    bool forget(const QString &endpoint) const;

private:
    /// 为当前配置和规范化端点生成 Windows 凭据名称。
    /// @param endpoint 原始网关地址。
    QString target(const QString &endpoint) const;
    QByteArray profile_;
};
} // namespace agentcad
