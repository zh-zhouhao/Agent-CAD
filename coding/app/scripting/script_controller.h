#pragma once
#include "../../python/bridge.h"
#include "drawing/canvas.h"
#include <QLibrary>

namespace agentcad
{
class ScriptController final
{
public:
    /// 从应用目录载入配套 Python 模块和宿主 SDK。
    ScriptController();
    /// 在模块仍已装载时释放 Python 引擎。
    ~ScriptController();
    /// 判断命令名称是否由已启用的插件注册。
    /// @param command 用户输入的命令名。
    bool registered(const QString &command) const;

    /// 返回引擎上次报告的插件列表及状态。
    const std::vector<scripts::Plugin> &plugins() const
    {
        return plugins_;
    }

    /// 将控制台的一次提交交给图纸事务执行。
    /// @param canvas 目标画布。
    /// @param source 本次提交的 Python 源码。
    /// @param multiline 是否按多行源码执行。
    QString console(Canvas &canvas, const QString &source, bool multiline);
    /// 通知 Python 引擎丢弃指定图纸的控制台会话。
    /// @param canvas 将关闭的画布。
    void forgetConsole(const Canvas &canvas);
    /// 执行不需要图纸上下文的 SDK 管理动作。
    /// @param action 管理动作名称。
    /// @param argument 传递给动作的文本参数。
    QString manage(const std::string &action, const QString &argument);
    /// 建立脚本的文档回调，在复合命令中运行并按结果更新画布。
    /// @param canvas 脚本目标画布。
    /// @param action 宿主分派的动作名称。
    /// @param argument 脚本源码、路径或动作参数。
    QString execute(Canvas &canvas, const std::string &action, const QString &argument);

private:
    /// 在主线程调用引擎，更新插件状态并返回输出。
    /// @param action 宿主分派的动作名称。
    /// @param arg 传递给动作的文本参数。
    /// @param ctx 可选的当前图纸上下文。
    QString invoke(const std::string &action, const QString &arg, scripts::Context *ctx);
    QLibrary library_;
    scripts::Engine *engine_ = nullptr;
    std::vector<scripts::Plugin> plugins_;
};
} // namespace agentcad
