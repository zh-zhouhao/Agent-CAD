#include "scripting/script_controller.h"
#include <QCoreApplication>
#include <QFileInfo>
#include <QThread>
#include <algorithm>

namespace agentcad
{
/// 从应用目录载入配套 Python 模块和宿主 SDK。
ScriptController::ScriptController() : library_(QCoreApplication::applicationDirPath() + "/cad_python.dll")
{
    // 只从应用目录加载配套引擎和 SDK。启动自检与正常开图必须经过同一初始化过程。
    library_.setLoadHints(QLibrary::PreventUnloadHint);
    auto create = reinterpret_cast<scripts::CreateEngine>(library_.resolve("createCadPythonV10"));
    if (!create)
        throw std::runtime_error(("无法加载 cad_python.dll，请检查宿主版本及 CPython 3.13 运行库。\n" + library_.errorString()).toStdString());

    const auto root = QCoreApplication::applicationDirPath() + "/python";
    for (const auto *file : {"/cad/__init__.py", "/cad/_operation_registry.py", "/cad/_host.py", "/cad/_console.py",
                             "/cad/_recording.py", "/cad/hole_table.py", "/cad/_assistant.py", "/cad/_assistant_geometry.py",
                             "/cad/_agent_tools.py"})
        if (!QFileInfo(root + file).isFile())
            throw std::runtime_error(("缺少宿主 Python 模块 " + root + file).toStdString());

    try
    {
        // 先确认全部配套脚本存在，再让 DLL 启动解释器和执行模块导入。
        engine_ = create(root.toStdWString());
    }
    catch (const std::exception &error)
    {
        throw std::runtime_error(std::string("Python 初始化失败，请检查 CPython 和 cad 包。\n") + error.what());
    }
}

/// 在模块仍已装载时释放 Python 引擎。
ScriptController::~ScriptController()
{
    engine_->release();
}

/// 判断命令名称是否由已启用的插件注册。
/// @param command 用户输入的命令名。
bool ScriptController::registered(const QString &command) const
{
    const auto name = command.trimmed().toUpper().toStdString();
    for (const auto &plugin : plugins_)
        if (plugin.enabled && std::find(plugin.commands.begin(), plugin.commands.end(), name) != plugin.commands.end())
            return true;
    return false;
}

/// 在主线程调用引擎，更新插件状态并返回输出。
/// @param action 宿主分派的动作名称。
/// @param arg 传递给动作的文本参数。
/// @param ctx 可选的当前图纸上下文。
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

/// 将控制台的一次提交交给图纸事务执行。
/// @param canvas 目标画布。
/// @param source 本次提交的 Python 源码。
/// @param multiline 是否按多行源码执行。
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

/// 通知 Python 引擎丢弃指定图纸的控制台会话。
/// @param canvas 将关闭的画布。
void ScriptController::forgetConsole(const Canvas &canvas)
{
    manage("forget_console", canvas.consoleId);
}

/// 执行不需要图纸上下文的 SDK 管理动作。
/// @param action 管理动作名称。
/// @param argument 传递给动作的文本参数。
QString ScriptController::manage(const std::string &action, const QString &argument)
{
    return invoke(action, argument, nullptr);
}

/// 建立脚本的文档回调，在复合命令中运行并按结果更新画布。
/// @param canvas 脚本目标画布。
/// @param action 宿主分派的动作名称。
/// @param argument 脚本源码、路径或动作参数。
QString ScriptController::execute(Canvas &canvas, const std::string &action, const QString &argument)
{
    auto &session = canvas.session;
    // 工具查询与规划共用只读上下文。即使将来新增的 Python 工具误用写接口，宿主也拒绝执行。
    const bool planning = action == "agent_tool" || action == "assistant_plan";
    const auto requireWrite = [planning]
    {
        if (planning)
            throw std::logic_error("助手查询与规划阶段不能改变图纸或视图");
    };
    bool fit = false;
    std::optional<ViewAngles> orientation;
    QStringList objectCommands;
    std::optional<Canvas::ObjectView> objectView;
    std::vector<Handle> createdSolids;
    bool showCreated = false;
    // 脚本可在同一事务内先画再捕捉。只缓存两次写入之间的模型索引。
    std::optional<SnapIndex> snaps;
    // 固定文档与选择快照。脚本只能经业务服务写入，不向解释器暴露数据库或 Qt 指针。
    scripts::Context context{canvas.title.toStdWString(),
                             canvas.path().toStdWString(),
                             {session.selection().begin(), session.selection().end()},
                             // 从当前脚本事务读取模型，脚本内查询可看到本次已应用的编辑。
                             [&]() -> const ModelSnapshot & { return session.model(); },
                             // 先使捕捉缓存失效，再提交一批编辑并跟踪新建的三维实体。
                             // 参数 batch 为脚本请求执行的编辑批次。
                             [&](const auto &batch)
                             {
                                 requireWrite();
                                 snaps.reset();
                                 const auto ids = session.apply(batch);
                                 for (std::size_t i = 0; i < batch.size(); ++i)
                                     if (std::holds_alternative<AddSolid>(batch[i]) || std::holds_alternative<ExtrudeProfile>(batch[i]))
                                         createdSolids.push_back(ids.at(i));
                                 return ids;
                             },
                             // 登记全图缩放请求，实际相机调整留到脚本提交成功后。
                             [&]
                             {
                                 requireWrite();
                                 fit = true;
                                 if (!objectCommands.empty())
                                     objectCommands << "ZOOM_EXTENTS";
                             },
                             // 先使捕捉缓存失效，再经会话校验和修改实体属性。
                             // 参数 ids 为要编辑的实体句柄列表，field 为待修改的几何字段，
                             // value 为该字段的新值。
                             [&](const auto &ids, auto field, const auto &value)
                             {
                                 requireWrite();
                                 snaps.reset();
                                 return session.setGeometry(ids, field, value);
                             },
                             session.document().hasWorkingFile(),
                             // 只记录显示请求，提交前按脚本最终模型统一校验。
                             // 参数 name 为脚本传入的视图名。
                             [&](const std::string &name)
                             {
                                 requireWrite();
                                 const auto token = QString::fromStdString(name);
                                 if (auto preset = input::viewPreset(token))
                                     orientation = preset;
                                 else
                                     objectCommands << token;
                             },
                             // 按需建立当前事务的捕捉索引，在公差内查找最近捕捉点。
                             // 参数 point 为查询位置，tolerance 为模型空间公差，
                             // base 为垂足或切点计算用的可选基点。
                             [&](Point3d point, double tolerance, std::optional<Point3d> base)
                             {
                                 if (!snaps)
                                     snaps.emplace(session.model());
                                 return snaps->nearest(point, tolerance, base);
                             },
                             // 经文档服务查询两个三维实体是否干涉。
                             // 参数 first 为第一个实体句柄，second 为第二个实体句柄。
                             [&](Handle first, Handle second) { return session.document().interferes(first, second); },
                             [&](Handle id) { return session.document().inspectSolid(id); },
                             [&](Handle first, Handle second) { return session.document().clearance(first, second); }};
    QString output;
    try
    {
        // Python 可发出多笔写入。以单次宿主调用作为事务边界，整段共享一次提交或回滚。
        // 在会话事务中调用 Python 引擎，并保存返回输出。
        session.runCommand(
            [&]
            {
                output = invoke(action, argument, &context);
                // 后续布尔操作可能消耗新建的工具体，不能因此打断二维绘图。
                showCreated = std::any_of(createdSolids.begin(), createdSolids.end(), [&](Handle id) { return session.model().visible(id); });
                // 仍在文档事务内。空选集、对象已删除等错误必须连同脚本写入一起回滚。
                if (!objectCommands.empty())
                {
                    const bool spatial = canvas.spatialMode() || showCreated || (orientation && (orientation->azimuth != 0 || orientation->elevation != pi / 2));
                    objectView = canvas.planObjectView(objectCommands, spatial);
                }
            });
    }
    catch (...)
    {
        canvas.refresh();
        if (canvas.changed)
            canvas.changed();
        throw;
    }
    if (canvas.changed && !objectView)
        canvas.changed();
    // 仅在整条脚本提交成功后切换相机。中途异常不能留下半完成的视图操作。
    if (showCreated)
        canvas.showSolids(orientation);
    else if (orientation)
        canvas.setView(*orientation);
    else if (!objectView)
        canvas.refresh(fit);
    if (objectView)
        canvas.applyObjectView(std::move(*objectView));
    return output;
}
} // namespace agentcad
