#include "scripting/script_controller.h"
#include <QCoreApplication>
#include <QFileInfo>
#include <QThread>
#include <algorithm>

namespace agentcad
{
ScriptController::ScriptController() : library_(QCoreApplication::applicationDirPath() + "/cad_python.dll")
{
    // 只从应用目录加载配套引擎和 SDK。启动自检与正常开图必须经过同一初始化过程。
    library_.setLoadHints(QLibrary::PreventUnloadHint);
    auto create = reinterpret_cast<scripts::CreateEngine>(library_.resolve("createCadPythonV9"));
    if (!create)
        throw std::runtime_error(("无法加载 cad_python.dll，请检查宿主版本及 CPython 3.13 运行库。\n" + library_.errorString()).toStdString());

    const auto root = QCoreApplication::applicationDirPath() + "/python";
    for (const auto *file : {"/cad/__init__.py", "/cad/_host.py", "/cad/_console.py", "/cad/_recording.py", "/cad/hole_table.py",
                             "/cad/_assistant.py", "/cad/_assistant_geometry.py", "/cad/_assistant_intents.py"})
        if (!QFileInfo(root + file).isFile())
            throw std::runtime_error(("缺少宿主 Python 模块 " + root + file).toStdString());

    try
    {
        engine_ = create(root.toStdWString());
    }
    catch (const std::exception &error)
    {
        throw std::runtime_error(std::string("Python 初始化失败，请检查 CPython 和 cad 包。\n") + error.what());
    }
}

ScriptController::~ScriptController()
{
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
    auto result = engine_->run(action, arg.toStdWString(), ctx);
    if (!result.ok)
        throw std::runtime_error(result.output);
    plugins_ = std::move(result.plugins);
    auto output = QString::fromStdString(result.output);
    // 控制台保留 print 的前导空白与换行，文件及插件命令维持原日志格式。
    return action.rfind("console:", 0) == 0 ? output : output.trimmed();
}

QString ScriptController::console(Canvas &canvas, const QString &source, bool multiline)
{
    if (source.trimmed().isEmpty())
        return {};
    if (canvas.session.busy())
        throw std::logic_error("请等待当前命令结束");
    canvas.cancelPreview();
    // 每次回车或执行整段都只进入一次 Session::runCommand。
    const std::string action = multiline ? "console:block:" : "console:line:";
    return execute(canvas, action + canvas.consoleId.toStdString(), source);
}

void ScriptController::forgetConsole(const Canvas &canvas)
{
    manage("forget_console", canvas.consoleId);
}

QString ScriptController::manage(const std::string &action, const QString &argument)
{
    return invoke(action, argument, nullptr);
}

QString ScriptController::execute(Canvas &canvas, const std::string &action, const QString &argument)
{
    auto &session = canvas.session;
    bool fit = false;
    std::optional<ViewAngles> orientation;
    std::vector<Handle> createdSolids;
    // 脚本可在同一事务内先画再捕捉。只缓存两次写入之间的模型索引。
    std::optional<SnapIndex> snaps;
    // 固定文档与选择快照。脚本只能经业务服务写入，不向解释器暴露数据库或 Qt 指针。
    scripts::Context context{canvas.title.toStdWString(),
                             canvas.path().toStdWString(),
                             {session.selection().begin(), session.selection().end()},
                             [&]() -> const ModelSnapshot & { return session.model(); },
                             [&](const auto &batch)
                             {
                                 snaps.reset();
                                 const auto ids = session.apply(batch);
                                 for (std::size_t i = 0; i < batch.size(); ++i)
                                     if (std::holds_alternative<AddSolid>(batch[i]) || std::holds_alternative<ExtrudeProfile>(batch[i]))
                                         createdSolids.push_back(ids.at(i));
                                 return ids;
                             },
                             [&] { fit = true; },
                             [&](const auto &ids, auto field, const auto &value)
                             {
                                 snaps.reset();
                                 return session.setGeometry(ids, field, value);
                             },
                             session.document().hasWorkingFile(),
                             [&](const std::string &name)
                             {
                                 orientation = input::viewPreset(QString::fromStdString(name));
                                 if (!orientation)
                                     throw std::invalid_argument("未知标准视图");
                             },
                             [&](Point3d point, double tolerance, std::optional<Point3d> base)
                             {
                                 if (!snaps)
                                     snaps.emplace(session.model());
                                 return snaps->nearest(point, tolerance, base);
                             },
                             [&](Handle first, Handle second) { return session.document().interferes(first, second); }};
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
    // 仅在整条脚本提交成功后切换相机。中途异常不能留下半完成的视图操作。
    // 工具体可能在后续布尔操作中被消耗，不能因为短暂创建过实体就打断二维绘图。
    if (std::any_of(createdSolids.begin(), createdSolids.end(), [&](Handle id) { return session.model().visible(id); }))
        canvas.showSolids(orientation);
    else if (orientation)
        canvas.setView(*orientation);
    else
        canvas.refresh(fit);
    return output;
}
} // namespace agentcad
