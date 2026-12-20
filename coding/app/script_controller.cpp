#include "script_controller.h"
#include <QCoreApplication>
#include <QFileInfo>
#include <QThread>
#include <algorithm>

namespace pythonoda
{
ScriptController::ScriptController() : library_(QCoreApplication::applicationDirPath() + "/cad_python.dll")
{
    // 仅从应用目录按需加载。未安装脚本引擎时，原生绘图和 DWG 读写仍可工作。
    library_.setLoadHints(QLibrary::PreventUnloadHint);
}

ScriptController::~ScriptController()
{
    if (engine_)
        engine_->release();
}

bool ScriptController::available() const
{
#ifdef PYTHONODA_WITH_PYTHON
    return QFileInfo::exists(library_.fileName());
#else
    return false;
#endif
}

bool ScriptController::registered(const QString &command) const
{
    const auto name = command.trimmed().toUpper().toStdString();
    for (const auto &plugin : plugins_)
        if (plugin.enabled && std::find(plugin.commands.begin(), plugin.commands.end(), name) != plugin.commands.end())
            return true;
    return false;
}

#ifdef PYTHONODA_WITH_PYTHON
QString ScriptController::invoke(const std::string &action, const QString &arg, scripts::Context *ctx)
{
    if (QThread::currentThread() != QCoreApplication::instance()->thread())
        throw std::logic_error("脚本必须在主线程执行");
    if (!available())
        throw std::runtime_error("脚本组件未安装");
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
#else
// 纯原生预设从编译期移除模块解析和执行路径，目录里存在同名 DLL 也不会加载。
QString ScriptController::manage(const std::string &, const QString &)
{
    throw std::logic_error("当前构建不包含脚本功能");
}

QString ScriptController::execute(Canvas &, const std::string &, const QString &)
{
    throw std::logic_error("当前构建不包含脚本功能");
}
#endif
} // namespace pythonoda
