#pragma once
#include <QJsonObject>
#include <QStringList>
#include <QVector>

namespace pythonoda::assistant
{
struct Entry
{
    QString id, version, title, source;
    QStringList keywords;
    QJsonObject rule;
    QString citation() const;
};

QVector<Entry> readKnowledge(const QString &path);
int retrieve(const QVector<Entry> &entries, const QString &query);
} // namespace pythonoda::assistant
