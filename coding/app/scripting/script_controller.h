#pragma once
#include "../../python/bridge.h"
#include "drawing/canvas.h"
#include <QLibrary>

namespace pythonoda
{
class ScriptController final
{
public:
    ScriptController();
    ~ScriptController();
    bool registered(const QString &command) const;

    const std::vector<scripts::Plugin> &plugins() const
    {
        return plugins_;
    }

    QString console(Canvas &canvas, const QString &source, bool multiline);
    void forgetConsole(const Canvas &canvas);
    QString manage(const std::string &action, const QString &argument);
    QString execute(Canvas &canvas, const std::string &action, const QString &argument);

private:
    QString invoke(const std::string &action, const QString &arg, scripts::Context *ctx);
    QLibrary library_;
    scripts::Engine *engine_ = nullptr;
    std::vector<scripts::Plugin> plugins_;
};
} // namespace pythonoda
