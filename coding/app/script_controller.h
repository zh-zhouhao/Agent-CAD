#pragma once
#include "../python/bridge.h"
#include "canvas.h"
#include <QLibrary>

namespace pythonoda
{
class ScriptController final
{
public:
    ScriptController();
    ~ScriptController();
    bool available() const;
    bool registered(const QString &command) const;

    const std::vector<scripts::Plugin> &plugins() const
    {
        return plugins_;
    }

    QString manage(const std::string &action, const QString &argument);
    QString execute(Canvas &canvas, const QString &path, const std::string &action, const QString &argument);

private:
    QString invoke(const std::string &action, const QString &arg, scripts::Context *ctx);
    QLibrary library_;
    scripts::Engine *engine_ = nullptr;
    std::vector<scripts::Plugin> plugins_;
};
} // namespace pythonoda
