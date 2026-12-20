#include "script_controller.h"
#include <QCoreApplication>
#include <QThread>
#include <algorithm>

namespace pythonoda
{
ScriptController::ScriptController() : library_(QCoreApplication::applicationDirPath() + "/cad_python.dll")
{
    // 固定使用本次构建的模块，避免从其他安装目录加载不匹配的引擎。
    library_.setLoadHints(QLibrary::PreventUnloadHint);
}

ScriptController::~ScriptController()
{
    if (engine_)
        engine_->release();
}

bool ScriptController::registered(const QString &command) const
{
    const auto name = command.trimmed().toUpper().toStdString();
    for (const auto &plugin : plugins_)
        if (plugin.enabled && std::find(plugin.commands.begin(), plugin.commands.end(), name) != plugin.commands.end())
            return true;
    return false;
}

QString ScriptController::invoke(const std::string &action, const QString &arg, scripts::Context *ctx)
{
    if (QThread::currentThread() != QCoreApplication::instance()->thread())
        throw std::logic_error("脚本必须在主线程执行");
    if (!engine_)
    {
        auto create = reinterpret_cast<scripts::CreateEngine>(library_.resolve("createCadPythonV2"));
        if (!create)
            throw std::runtime_error(library_.errorString().toStdString());
        engine_ = create();
    }
    auto result = engine_->run(action, arg.toStdWString(), ctx);
    if (!result.ok)
        throw std::runtime_error(result.output);
    plugins_ = std::move(result.plugins);
    return QString::fromStdString(result.output).trimmed();
}

QString ScriptController::manage(const std::string &action, const QString &argument)
{
    return invoke(action, argument, nullptr);
}

QString ScriptController::execute(Canvas &canvas, const std::string &action, const QString &argument)
{
    auto &session = canvas.session;
    bool fit = false;
    // 固定文档与选择快照。脚本只能经业务服务写入，不向解释器暴露数据库或 Qt 指针。
    scripts::Context context{canvas.title.toStdWString(),
                             canvas.path().toStdWString(),
                             {session.selection().begin(), session.selection().end()},
                             [&]() -> const ModelSnapshot & { return session.model(); },
                             [&](const auto &batch) { return session.apply(batch); },
                             [&] { fit = true; },
                             [&](const auto &ids, auto field, const auto &value) { return session.setGeometry(ids, field, value); },
                             session.drawing().hasWorkingFile()};
    QString output;
    try
    {
        session.runCommand([&] { output = invoke(action, argument, &context); });
    }
    catch (...)
    {
        canvas.refresh();
        if (canvas.changed)
            canvas.changed();
        throw;
    }
    if (canvas.changed)
        canvas.changed();
    canvas.refresh(fit);
    return output;
}
} // namespace pythonoda
