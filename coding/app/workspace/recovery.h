#pragma once

#include <QDir>
#include <QLockFile>
#include <optional>
#include <agentcad/commands/session.h>

namespace agentcad
{
struct RecoveryEntry
{
    QString key;
    QString name;
    QString source;
    QStringList generations;
};

// 一张图独占一个恢复目录。析构只释放锁，只有明确保存或放弃才能删除恢复数据。
class RecoverySlot final
{
public:
    /// 枚举可恢复且未被活动工作区占用的图纸条目。
    /// @param root 工作区恢复根目录。
    static QList<RecoveryEntry> pending(const QDir &root);
    /// 创建或查找恢复目录，并尝试取得独占使用权。
    /// @param root 工作区恢复根目录。
    /// @param key 已有恢复目录的键，留空时创建新目录。
    static std::unique_ptr<RecoverySlot> acquire(const QDir &root, const QString &key = {});
    /// 为新提交的修订写一份恢复副本，并轮换旧快照。
    /// @param session 提供文档与修订的命令会话。
    /// @param name 恢复列表显示的图纸名称。
    bool checkpoint(Session &session, const QString &name);
    /// 汇总此恢复槽位的快照路径和用于显示的图纸信息。
    RecoveryEntry entry() const;
    /// 删除该图纸保留的恢复副本和恢复信息。
    bool discard();

private:
    /// 绑定恢复目录并配置用于跨进程保护的锁。
    /// @param folder 该图纸独用的恢复目录。
    explicit RecoverySlot(QDir folder);
    QDir folder_;
    QLockFile lock_;
    std::optional<std::size_t> revision_;
};
} // namespace agentcad
