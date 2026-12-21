#include "assistant/gateway_key.h"
#include "workspace/profile.h"
#include <QCryptographicHash>
#include <QFileInfo>
#include <Windows.h>
#include <memory>
#include <agentcad/assistant/chat_client.h>
#include <wincred.h>

namespace agentcad
{
namespace
{
/// 清理 Windows 返回的凭据缓冲区并释放其内存。
/// @param credential 系统分配的凭据结构。
void releaseCredential(PCREDENTIALW credential)
{
    if (credential->CredentialBlob)
        SecureZeroMemory(credential->CredentialBlob, credential->CredentialBlobSize);
    CredFree(credential);
}

/// 校验密钥字节能否用作请求头。
/// @param key 待校验的密钥。
bool validKey(const QByteArray &key)
{
    return !key.isEmpty() && !key.contains('\0') && !key.contains('\r') && !key.contains('\n');
}
} // namespace

/// 绑定 Windows 凭据查找所使用的工作区配置。
/// @param preferences 工作区配置文件路径。
GatewayKey::GatewayKey(const QString &preferences)
{
    if (!preferences.isEmpty())
        profile_ = QFileInfo(preferences).absoluteFilePath().toCaseFolded().toUtf8();
}

/// 为当前配置和规范化端点生成 Windows 凭据名称。
/// @param endpoint 原始网关地址。
QString GatewayKey::target(const QString &endpoint) const
{
    const auto url = assistant::resolveEndpoint(endpoint);
    if (profile_.isEmpty() || !assistant::validEndpoint(url))
        return {};
    // 凭据名不区分大小写，URL 路径却可能区分。摘要保留端口及完整路径差异，
    // 同时让 /v1 和自动补全后的同一聊天接口共用密钥。摘要不含任何密钥材料。
    const auto id = QCryptographicHash::hash(profile_ + '\0' + url.toEncoded(), QCryptographicHash::Sha256).toHex();
    // 旧工作区的读、写、忘记走同一凭据名，不复制密钥，也不跨配置目录回退。
    const char *prefix = CAD_PRODUCT_NAME;
    for (const char *name : legacyProfileNames)
    {
        if (profile_.endsWith("/" + QByteArray(name).toLower() + "/workspace.ini"))
        {
            prefix = name;
            break;
        }
    }
    return QString::fromLatin1(prefix) + "/Assistant/v1/" + QString::fromLatin1(id);
}

/// 查询当前端点的凭据状态，按需读取密钥。
/// @param endpoint 待查询的网关地址。
/// @param key 可选的密钥输出缓冲。
GatewayKey::State GatewayKey::read(const QString &endpoint, QByteArray *key) const
{
    if (key)
        key->clear();
    const auto name = target(endpoint).toStdWString();
    if (name.empty())
        return State::Missing;

    PCREDENTIALW raw = nullptr;
    if (!CredReadW(name.c_str(), CRED_TYPE_GENERIC, 0, &raw))
        return GetLastError() == ERROR_NOT_FOUND ? State::Missing : State::Unavailable;
    const std::unique_ptr<CREDENTIALW, decltype(&releaseCredential)> credential(raw, releaseCredential);
    if (!raw->CredentialBlob || !raw->CredentialBlobSize || raw->CredentialBlobSize > CRED_MAX_CREDENTIAL_BLOB_SIZE)
        return State::Unavailable;
    const auto view = QByteArray::fromRawData(reinterpret_cast<const char *>(raw->CredentialBlob), int(raw->CredentialBlobSize));
    if (!validKey(view))
        return State::Unavailable;
    // 状态查询不复制密钥到界面。实际需要发送时才拷贝，Windows 返回的缓冲区随即清零。
    if (key)
        *key = QByteArray(view.constData(), view.size());
    return State::Saved;
}

/// 校验并保存当前端点的密钥到系统凭据库。
/// @param endpoint 密钥所属的网关地址。
/// @param key 待写入的密钥字节。
QString GatewayKey::save(const QString &endpoint, QByteArray key) const
{
    auto name = target(endpoint).toStdWString();
    if (name.empty() || !validKey(key))
        return "请检查地址和密钥，密钥不能包含换行或空字符。";
    if (key.size() > CRED_MAX_CREDENTIAL_BLOB_SIZE)
        return QString("密钥超过 Windows 凭据上限（%1 字节）。").arg(CRED_MAX_CREDENTIAL_BLOB_SIZE);

    CREDENTIALW credential{};
    credential.Type = CRED_TYPE_GENERIC;
    credential.TargetName = name.data();
    credential.Persist = CRED_PERSIST_LOCAL_MACHINE;
    credential.CredentialBlob = reinterpret_cast<LPBYTE>(key.data());
    credential.CredentialBlobSize = DWORD(key.size());
    const bool saved = CredWriteW(&credential, 0) != FALSE;
    SecureZeroMemory(key.data(), size_t(key.size()));
    if (!saved)
        return "无法保存密钥，请检查 Windows 凭据管理器权限。";
    return {};
}

/// 删除当前端点对应的系统凭据。
/// @param endpoint 要忘记密钥的网关地址。
bool GatewayKey::forget(const QString &endpoint) const
{
    const auto name = target(endpoint).toStdWString();
    return !name.empty() && (CredDeleteW(name.c_str(), CRED_TYPE_GENERIC, 0) || GetLastError() == ERROR_NOT_FOUND);
}
} // namespace agentcad
