#include "assistant/gateway_key.h"
#include "workspace/profile.h"
#include <QCryptographicHash>
#include <QFileInfo>
#include <Windows.h>
#include <memory>
#include <pythonoda/assistant/chat_client.h>
#include <wincred.h>

namespace pythonoda
{
namespace
{
void releaseCredential(PCREDENTIALW credential)
{
    if (credential->CredentialBlob)
        SecureZeroMemory(credential->CredentialBlob, credential->CredentialBlobSize);
    CredFree(credential);
}

bool validKey(const QByteArray &key)
{
    return !key.isEmpty() && !key.contains('\0') && !key.contains('\r') && !key.contains('\n');
}
} // namespace

GatewayKey::GatewayKey(const QString &preferences)
{
    if (!preferences.isEmpty())
        profile_ = QFileInfo(preferences).absoluteFilePath().toCaseFolded().toUtf8();
}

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

bool GatewayKey::forget(const QString &endpoint) const
{
    const auto name = target(endpoint).toStdWString();
    return !name.empty() && (CredDeleteW(name.c_str(), CRED_TYPE_GENERIC, 0) || GetLastError() == ERROR_NOT_FOUND);
}
} // namespace pythonoda
