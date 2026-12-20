#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <pythonoda/commands/session.h>

namespace pythonoda
{
class ScriptController;
class Canvas;

// 停止录制后不再持有源文档，可切换或关闭原图。预览、回放和导出共享同一份代码。
class DrawingTemplate final
{
public:
    DrawingTemplate(ScriptController &scripts, const Recording &recording);
    void configure(const QJsonObject &values);
    void play(Canvas &canvas, const QJsonArray &order = {});
    void saveScript(const QString &path) const;
    QString publish(const QString &folder, const QString &command) const;

    QString source() const
    {
        return preview_.value("source").toString();
    }

    QJsonArray parameters() const
    {
        return preview_.value("parameters").toArray();
    }

    QJsonArray targets() const
    {
        return preview_.value("targets").toArray();
    }

    bool ambiguous() const
    {
        return preview_.value("ambiguous").toBool();
    }

    bool validated() const
    {
        return validated_;
    }

private:
    QJsonObject generate(const QJsonObject &values, const QString &command) const;
    ScriptController &scripts_;
    QJsonArray steps_;
    QJsonObject values_, preview_;
    bool validated_ = false;
};
} // namespace pythonoda
