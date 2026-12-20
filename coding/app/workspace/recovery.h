#pragma once

#include <QDir>
#include <QLockFile>
#include <optional>
#include <pythonoda/commands/session.h>

namespace pythonoda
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
    static QList<RecoveryEntry> pending(const QDir &root);
    static std::unique_ptr<RecoverySlot> acquire(const QDir &root, const QString &key = {});
    bool checkpoint(Session &session, const QString &name);
    RecoveryEntry entry() const;
    bool discard();

private:
    explicit RecoverySlot(QDir folder);
    QDir folder_;
    QLockFile lock_;
    std::optional<std::size_t> revision_;
};
} // namespace pythonoda
