#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <agentcad/commands/session.h>

namespace agentcad
{
class ScriptController;
class Canvas;

// 停止录制后不再持有源文档，可切换或关闭原图。预览、回放和导出共享同一份代码。
class DrawingTemplate final
{
public:
    /// 从录制构造绘图模板并生成初始脚本预览。
    /// @param scripts 调用脚本生成器的控制器。
    /// @param recording 已经录制的操作序列。
    DrawingTemplate(ScriptController &scripts, const Recording &recording);
    /// 重新生成脚本预览并更新当前参数和验证状态。
    /// @param values 本次要应用的参数值。
    void configure(const QJsonObject &values);
    /// 在目标图纸上回放当前脚本，并标记回放验证成功。
    /// @param canvas 目标画布。
    /// @param order 显式的目标对象绑定顺序。
    void play(Canvas &canvas, const QJsonArray &order = {});
    /// 把当前生成的 Python 脚本保存到文件。
    /// @param path 目标 .py 路径。
    void saveScript(const QString &path) const;
    /// 把通过回放验证的模板发布为可加载插件。
    /// @param folder 存放新插件目录的上级目录。
    /// @param command 新插件命令名。
    QString publish(const QString &folder, const QString &command) const;

    /// 返回当前参数生成的 Python 源码。
    QString source() const
    {
        return preview_.value("source").toString();
    }

    /// 返回生成器提供的可调参数说明。
    QJsonArray parameters() const
    {
        return preview_.value("parameters").toArray();
    }

    /// 返回回放时需要由用户选中的目标类型。
    QJsonArray targets() const
    {
        return preview_.value("targets").toArray();
    }

    /// 判断目标对象是否需要手动消除同类匹配歧义。
    bool ambiguous() const
    {
        return preview_.value("ambiguous").toBool();
    }

    /// 报告当前脚本是否已经成功回放验证。
    bool validated() const
    {
        return validated_;
    }

private:
    /// 向脚本生成器提交录制步骤和参数，读取生成结果。
    /// @param values 用户提供的模板参数。
    /// @param command 可选的插件命令名。
    QJsonObject generate(const QJsonObject &values, const QString &command) const;
    ScriptController &scripts_;
    QJsonArray steps_;
    QJsonObject values_, preview_;
    bool validated_ = false;
};
} // namespace agentcad
