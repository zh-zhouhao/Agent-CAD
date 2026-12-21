#pragma once

#include <QStackedWidget>
#include <unordered_map>

namespace agentcad
{
class Canvas;
class ScriptController;
class ConsolePage;

// 控制台在独立的 ADS 窗口内，每张图拥有自己的输出、历史、单行草稿和多行编辑器。
class PythonConsole final : public QStackedWidget
{
public:
    /// 创建 Python 控制台页面容器及空图纸提示。
    /// @param scripts 用于执行脚本的控制器。
    explicit PythonConsole(ScriptController &scripts);
    /// 切换到指定图纸的控制台页，首次访问时创建该页。
    /// @param canvas 当前画布，为空时显示提示。
    void bind(Canvas *canvas);
    /// 删除指定画布拥有的控制台页面。
    /// @param canvas 将关闭的画布。
    void forget(Canvas *canvas);
    /// 将当前控制台页面的命令输入框置于焦点。
    void focusInput();
    /// 让当前控制台页面执行选定的 Python 文件。
    /// @param file Python 文件路径。
    void runFile(const QString &file);

private:
    ScriptController &scripts_;
    QWidget *empty_;
    std::unordered_map<Canvas *, ConsolePage *> pages_;
};
} // namespace agentcad
