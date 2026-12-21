#include "workspace/recovery.h"

#include <QDateTime>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QUuid>

namespace agentcad
{
namespace
{
/// 从受控目录枚举有效恢复快照，按新到旧返回。
/// @param folder 文档的恢复目录。
QStringList snapshots(const QDir &folder)
{
    // 清单只是展示信息。恢复路径始终由受控目录内的实际文件产生，不执行清单提供的任意路径。
    static const QRegularExpression pattern("^r[0-9]{12}\\.agcad$");
    QStringList paths;
    for (const auto &file : folder.entryInfoList({"r*.agcad"}, QDir::Files | QDir::NoSymLinks, QDir::Name | QDir::Reversed))
        if (pattern.match(file.fileName()).hasMatch())
            paths.append(file.absoluteFilePath());
    return paths;
}
} // namespace

/// 绑定恢复目录并配置用于跨进程保护的锁。
/// @param folder 该图纸独用的恢复目录。
RecoverySlot::RecoverySlot(QDir folder) : folder_(std::move(folder)), lock_(folder_.filePath("active.lock"))
{
    // 文档可能打开数小时。禁止按文件年龄抢锁，仍允许 Qt 清理已退出进程的锁。
    lock_.setStaleLockTime(0);
}

/// 创建或查找恢复目录，并尝试取得独占使用权。
/// @param root 工作区恢复根目录。
/// @param key 已有恢复目录的键，留空时创建新目录。
std::unique_ptr<RecoverySlot> RecoverySlot::acquire(const QDir &root, const QString &key)
{
    static const QRegularExpression pattern("^[0-9a-f]{32}$");
    const auto id = key.isEmpty() ? QUuid::createUuid().toString(QUuid::Id128) : key;
    if (!pattern.match(id).hasMatch() || (key.isEmpty() && !root.mkpath(id)))
        throw std::runtime_error("无法创建恢复目录");
    const QFileInfo dir(root.filePath(id));
    if (!dir.isDir() || dir.isSymLink())
        throw std::runtime_error("恢复目录不可用");
    auto slot = std::unique_ptr<RecoverySlot>(new RecoverySlot(QDir(dir.absoluteFilePath())));
    if (!slot->lock_.tryLock(0))
        return {};
    return slot;
}

/// 汇总此恢复槽位的快照路径和用于显示的图纸信息。
RecoveryEntry RecoverySlot::entry() const
{
    RecoveryEntry result{folder_.dirName(), "恢复图纸", {}, snapshots(folder_)};
    QFile info(folder_.filePath("source.json"));
    if (info.open(QIODevice::ReadOnly))
    {
        const auto data = QJsonDocument::fromJson(info.read(65536)).object();
        result.name = data.value("title").toString(result.name);
        result.source = data.value("source").toString();
    }
    return result;
}

/// 枚举可恢复且未被活动工作区占用的图纸条目。
/// @param root 工作区恢复根目录。
QList<RecoveryEntry> RecoverySlot::pending(const QDir &root)
{
    QList<RecoveryEntry> result;
    for (const auto &key : root.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks))
    {
        try
        {
            if (auto slot = acquire(root, key))
            {
                auto record = slot->entry();
                if (!record.generations.isEmpty())
                    result.append(std::move(record));
            }
        }
        catch (const std::exception &)
        {
            // 跳过无效目录，不能让单个坏条目阻断其他图纸的恢复。
        }
    }
    return result;
}

/// 为新提交的修订写一份恢复副本，并轮换旧快照。
/// @param session 提供文档与修订的命令会话。
/// @param name 恢复列表显示的图纸名称。
bool RecoverySlot::checkpoint(Session &session, const QString &name)
{
    if (session.busy() || !session.modified() || revision_ == session.revision())
        return false;
    const auto previous = snapshots(folder_);
    const auto seq = previous.isEmpty() ? 1 : QFileInfo(previous.front()).baseName().mid(1).toLongLong() + 1;
    QSaveFile info(folder_.filePath("source.json"));
    const auto json = QJsonDocument(QJsonObject{{"title", name}, {"source", QString::fromStdWString(session.document().path().native())}}).toJson();
    if (!info.open(QIODevice::WriteOnly) || info.write(json) != json.size() || !info.commit())
        throw std::runtime_error("无法写入恢复信息");
    // 先完整写入新工程 并独立重开校验，再轮换旧版本。失败时上一份仍可恢复。
    session.saveCopy(folder_.filePath(QString("r%1.agcad").arg(seq, 12, 10, QLatin1Char('0'))).toStdWString());
    revision_ = session.revision();
    for (int i = 1; i < previous.size(); ++i)
        if (!QFile::remove(previous.at(i)))
            throw std::runtime_error("已建立新恢复图，旧版本清理失败");
    return true;
}

/// 删除该图纸保留的恢复副本和恢复信息。
bool RecoverySlot::discard()
{
    bool ok = true;
    for (const auto &file : snapshots(folder_))
        if (!QFile::remove(file))
            ok = false;
    if (!ok)
        return false;
    revision_.reset();
    QFile::remove(folder_.filePath("source.json"));
    lock_.unlock();
    QDir().rmdir(folder_.absolutePath());
    return true;
}
} // namespace agentcad
