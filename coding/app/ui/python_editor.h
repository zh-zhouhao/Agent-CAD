#pragma once
#include <QPlainTextEdit>
#include <functional>

namespace agentcad::ui
{
/// 为 Python 文本框设置字体、换行及语法高亮。
/// @param edit 要配置的文本框。
void configureCode(QPlainTextEdit *edit);

class PythonPrompt final : public QPlainTextEdit
{
public:
    /// 初始化 Python 控制台的单行提示区。
    PythonPrompt();
    std::function<void()> submit;
    std::function<void(int)> recall;
    std::function<void(const QString &)> transfer;

protected:
    /// 处理提交、输入历史和文本编辑按键。
    /// @param event Qt 按键事件。
    void keyPressEvent(QKeyEvent *event) override;
    /// 处理粘贴和拖放，按输入行数选择单行框或编辑区。
    /// @param mime 包含粘贴或拖入内容的 MIME 对象。
    void insertFromMimeData(const QMimeData *mime) override;
};

class PythonEditor final : public QPlainTextEdit
{
public:
    /// 创建多行 Python 编辑器及其行号栏。
    PythonEditor();
    std::function<void()> submit;

protected:
    /// 处理多行执行快捷键、缩进和默认文本编辑。
    /// @param event Qt 按键事件。
    void keyPressEvent(QKeyEvent *event) override;
    /// 编辑器尺寸变化时重新布局行号栏。
    /// @param event Qt 尺寸变化事件。
    void resizeEvent(QResizeEvent *event) override;
    /// 在行号栏绘制事件中绘制可见文本块的行号。
    /// @param object 被监视的控件。
    /// @param event 收到的 Qt 事件。
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    /// 按当前布局计算行号栏位置并更新编辑区边距。
    void layoutNumbers();
    QWidget *numbers_;
};
} // namespace agentcad::ui
