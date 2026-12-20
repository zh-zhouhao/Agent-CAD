#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <cmath>
#include <pythonoda/assistant/knowledge.h>
#include <stdexcept>

namespace pythonoda::assistant
{
namespace
{
void check(bool ok)
{
    if (!ok)
        throw std::invalid_argument("知识库格式错误。请核对 schema、唯一编号、来源、关键词和孔位规则");
}

QString field(const QJsonObject &obj, const QString &name)
{
    const auto value = obj.value(name).toString().trimmed();
    check(!value.isEmpty() && value.size() <= 200 && !value.contains('\n') && !value.contains('\r'));
    return value;
}
} // namespace

QString Entry::citation() const
{
    return QString("%1 · %2 v%3\n%4").arg(title, id, version, source);
}

QVector<Entry> readKnowledge(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        throw std::runtime_error("无法读取孔位知识库，请选择本地 JSON 文件");
    const auto data = file.read(1024 * 1024 + 1);
    check(data.size() <= 1024 * 1024);
    const auto root = QJsonDocument::fromJson(data).object();
    const auto items = root.value("entries").toArray();
    check(root.value("schema").toInt() == 1 && !items.isEmpty() && items.size() <= 256);
    QSet<QString> ids;
    QVector<Entry> entries;
    for (const auto &value : items)
    {
        const auto obj = value.toObject();
        Entry entry{field(obj, "id"), field(obj, "version"), field(obj, "title"), field(obj, "source"), {}, obj.value("rule").toObject()};
        check(!ids.contains(entry.id.toCaseFolded()));
        ids.insert(entry.id.toCaseFolded());
        for (const auto &keyword : obj.value("keywords").toArray())
        {
            const auto word = keyword.toString().trimmed();
            check(!word.isEmpty() && word.size() <= 64 && !entry.keywords.contains(word, Qt::CaseInsensitive));
            entry.keywords.append(word);
        }
        check(!entry.keywords.isEmpty());
        const auto &r = entry.rule;
        check(r.size() == 14 && r.value("layout").isBool() && !field(r, "layer").isEmpty());
        check(r.value("scope") == "layer" || r.value("scope") == "selection");
        for (const auto *key : {"diameter", "tolerance", "gap", "count", "pitch", "cx", "cy", "angle", "tx", "ty", "height"})
            check(r.value(key).isDouble() && std::isfinite(r.value(key).toDouble()));
        check(r.value("diameter").toDouble() >= 1e-6 && r.value("tolerance").toDouble() >= 0 && r.value("gap").toDouble() >= 0 &&
              r.value("pitch").toDouble() >= 1e-6 && r.value("height").toDouble() >= 0.01 && r.value("count").toInt() >= 3 &&
              r.value("count").toInt() <= 64);
        entries.append(entry);
    }
    return entries;
}

int retrieve(const QVector<Entry> &entries, const QString &query)
{
    // 未命中和同分都交给用户选择。模型不能在两个有效版本中自行猜测适用标准。
    // 完整编号优先。EX-PLATE 和 EX-PLATE4 属于不同规范，不能按前缀取第一条。
    int explicitHit = -1;
    for (int i = 0; i < entries.size(); ++i)
    {
        const QRegularExpression pattern("(?<![A-Za-z0-9_-])" + QRegularExpression::escape(entries[i].id) + "(?![A-Za-z0-9_-])",
                                         QRegularExpression::CaseInsensitiveOption);
        if (pattern.match(query).hasMatch())
        {
            if (explicitHit >= 0)
                return -1;
            explicitHit = i;
        }
    }
    if (explicitHit >= 0)
        return explicitHit;
    int best = 0, hit = -1;
    for (int i = 0; i < entries.size(); ++i)
    {
        const auto &entry = entries[i];
        int score = 0;
        for (const auto &word : entry.keywords)
            if (query.contains(word, Qt::CaseInsensitive))
                score += word.size();
        if (score > best)
        {
            best = score;
            hit = i;
        }
        else if (score == best)
            hit = -1;
    }
    return hit;
}
} // namespace pythonoda::assistant
