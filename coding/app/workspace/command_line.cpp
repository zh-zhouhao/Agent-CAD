#include "workspace/workspace.h"
#include <QKeyEvent>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QScrollBar>
#include <QStatusBar>

namespace agentcad
{
/// 把命令、结果或诊断追加到命令历史，并按需显示状态提示。
/// @param text 要记录的消息。
void Workspace::log(const QString &text)
{
    history_->appendPlainText(text);
    // 紧凑窗口可能只容纳两条历史。让本次命令结果可见，用户正在复制时保留选区。
    if (!history_->textCursor().hasSelection())
        history_->verticalScrollBar()->setValue(history_->verticalScrollBar()->maximum());
    if (isVisible() && !history_->isVisible())
        statusBar()->showMessage(text.section('\n', 0, 0), 5000);
}

/// 处理命令输入框的取消和历史浏览快捷键。
/// @param object 收到键盘事件的对象。
/// @param event 需要检查的 Qt 事件。
bool Workspace::eventFilter(QObject *object, QEvent *event)
{
    if (object == input_ && event->type() == QEvent::KeyPress)
    {
        const auto key = static_cast<QKeyEvent *>(event)->key();
        if (key == Qt::Key_Escape)
        {
            input_->clear();
            historyIndex_ = commands_.size();
            if (current())
                current()->activate(Canvas::Tool::Select);
            return true;
        }
        if ((key == Qt::Key_Up || key == Qt::Key_Down) && !commands_.isEmpty())
        {
            if (historyIndex_ == commands_.size())
                draft_ = input_->text();
            historyIndex_ = qBound(0, historyIndex_ + (key == Qt::Key_Up ? -1 : 1), commands_.size());
            input_->setText(historyIndex_ == commands_.size() ? draft_ : commands_.at(historyIndex_));
            return true;
        }
    }
    return QMainWindow::eventFilter(object, event);
}

/// 把用户输入分派给插件或当前画布，并回显命令结果。
/// @param line 要执行的命令行文本。
void Workspace::command(const QString &line)
{
    if (!current())
    {
        log("请先新建或打开图纸");
        return;
    }
    try
    {
        const int historyRevision = history_->document()->revision();
        // 已注册的插件命令由 Python 接收，其余输入交给当前画布分派。
        if (scripts.registered(line))
        {
            if (!runPlugin(line.trimmed().toUpper()))
                return;
        }
        else
            current()->execute(line);
        // 命令栏收起时，干涉检查等命令的结果会显示在状态栏，避免被命令回显立即覆盖。
        if (history_->isVisible() || history_->document()->revision() == historyRevision)
            log(">  " + line);
        else
            history_->appendPlainText(">  " + line);
    }
    catch (const std::exception &e)
    {
        log(QString::fromUtf8(e.what()));
    }
}

} // namespace agentcad
