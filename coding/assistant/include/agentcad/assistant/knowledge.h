#pragma once
#include <QJsonObject>
#include <QStringList>
#include <QVector>

namespace agentcad::assistant
{
struct Entry
{
    QString id, version, title, source;
    QStringList keywords;
    QJsonObject rule;
    /// 拼接供方案和诊断显示的知识库引用。
    QString citation() const;
};

/// 读取本地 JSON 知识库并校验模式、规则和条目。
/// @param path 知识库文件路径。
QVector<Entry> readKnowledge(const QString &path);
/// 按编号和关键词匹配唯一知识条目，歧义时返回未选中。
/// @param entries 可选知识库条目。
/// @param query 用户输入的查询。
int retrieve(const QVector<Entry> &entries, const QString &query);
} // namespace agentcad::assistant
