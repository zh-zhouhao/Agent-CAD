#include "python_editor.h"
#include <QKeyEvent>
#include <QMimeData>
#include <QPainter>
#include <QRegularExpression>
#include <QSyntaxHighlighter>
#include <QTextBlock>

namespace agentcad::ui
{
namespace
{
/// 判断按键是否为主键盘或小键盘的回车。
/// @param event 待判断的按键事件。
bool enter(const QKeyEvent *event)
{
    return event->key() == Qt::Key_Enter || event->key() == Qt::Key_Return;
}

// 只在 Qt 文档上着色，不在输入过程中调用解释器。三引号文本的状态随文本块传播。
class PythonColors final : public QSyntaxHighlighter
{
public:
    using QSyntaxHighlighter::QSyntaxHighlighter;

protected:
    /// 为一个 Python 文本块着色，并传播多行字符串状态。
    /// @param text 当前文档块的文本。
    void highlightBlock(const QString &text) override
    {
        static const QRegularExpression token(
            R"py((#.*)|(['"])|\b(False|None|True|and|as|assert|async|await|break|class|continue|def|del|elif|else|except|finally|for|from|global|if|import|in|is|lambda|nonlocal|not|or|pass|raise|return|try|while|with|yield)\b|\b(cad|print|len|range|enumerate|zip|list|tuple|dict|set|str|float|int|abs|sum|max|min|round)\b|\b(\d+(?:\.\d*)?(?:[eE][+-]?\d+)?)\b)py",
            QRegularExpression::UseUnicodePropertiesOption);
        int i = 0;
        int state = qMax(0, previousBlockState());
        while (i < text.size())
        {
            const int start = i;
            if (!state)
            {
                const auto hit = token.match(text, i);
                if (!hit.hasMatch())
                    break;
                i = hit.capturedEnd();
                if (hit.capturedStart(2) == -1)
                {
                    const QColor color = hit.capturedStart(1) >= 0   ? "#829bb2"
                                         : hit.capturedStart(3) >= 0 ? "#d3a5ff"
                                         : hit.capturedStart(4) >= 0 ? "#71d2ff"
                                                                     : "#ffca80";
                    setFormat(hit.capturedStart(), hit.capturedLength(), color);
                    continue;
                }
            }
            const int begin = state ? start : i - 1;
            const QChar quote = state ? QChar(state) : text[begin];
            const QString triple(3, quote);
            if (!state && text.midRef(begin, 3) == triple)
            {
                state = quote.unicode();
                i += 2;
            }
            while (i < text.size())
            {
                if (text[i] == '\\')
                    i = qMin(text.size(), i + 2);
                else if (text[i] == quote && (!state || text.midRef(i, 3) == triple))
                {
                    i += state ? 3 : 1;
                    state = 0;
                    break;
                }
                else
                    ++i;
            }
            setFormat(begin, i - begin, QColor("#96dfaf"));
        }
        setCurrentBlockState(state);
    }
};
} // namespace

/// 为 Python 文本框设置字体、换行及语法高亮。
/// @param edit 要配置的文本框。
void configureCode(QPlainTextEdit *edit)
{
    QFont font("Consolas", 11);
    font.setStyleHint(QFont::Monospace);
    edit->setFont(font);
    edit->setTabStopDistance(4 * QFontMetricsF(font).horizontalAdvance(' '));
    edit->setLineWrapMode(QPlainTextEdit::NoWrap);
}

/// 初始化 Python 控制台的单行提示区。
PythonPrompt::PythonPrompt()
{
    configureCode(this);
    new PythonColors(document());
    setObjectName("pythonPrompt");
    setAccessibleName("Python 单行输入");
    setPlaceholderText("输入表达式或语句    Enter 执行    ↑ ↓ 历史");
    setFixedHeight(fontMetrics().height() + 21);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setTabChangesFocus(true);
}

/// 处理提交、输入历史和文本编辑按键。
/// @param event Qt 按键事件。
void PythonPrompt::keyPressEvent(QKeyEvent *event)
{
    if (enter(event))
    {
        if (event->modifiers().testFlag(Qt::ShiftModifier))
        {
            transfer(toPlainText());
            clear();
        }
        else
            submit();
        return;
    }
    if (event->modifiers() == Qt::NoModifier)
    {
        if (event->key() == Qt::Key_Up || event->key() == Qt::Key_Down)
        {
            recall(event->key() == Qt::Key_Up ? -1 : 1);
            return;
        }
        if (event->key() == Qt::Key_Escape)
        {
            clear();
            return;
        }
    }
    QPlainTextEdit::keyPressEvent(event);
}

/// 处理粘贴和拖放，按输入行数选择单行框或编辑区。
/// @param mime 包含粘贴或拖入内容的 MIME 对象。
void PythonPrompt::insertFromMimeData(const QMimeData *mime)
{
    // Ctrl+V、右键粘贴和拖入文本共用此入口。多行代码需用户显式执行，不能随粘贴自动提交。
    auto source = mime->text();
    source.replace("\r\n", "\n").replace('\r', '\n').replace(QChar::ParagraphSeparator, '\n').replace(QChar::LineSeparator, '\n');
    if (source.contains('\n'))
        transfer(source);
    else
        insertPlainText(source);
}

/// 创建多行 Python 编辑器及其行号栏。
PythonEditor::PythonEditor() : numbers_(new QWidget(this))
{
    configureCode(this);
    new PythonColors(document());
    numbers_->installEventFilter(this);
    // 行数变化时重新计算编辑器的行号区域。
    connect(this, &QPlainTextEdit::blockCountChanged, this, [this] { layoutNumbers(); });
    // 光标移到另一行时重绘行号。
    connect(this, &QPlainTextEdit::cursorPositionChanged, this, [this] { numbers_->update(); });
    // 文本区域请求重绘时同步刷新行号。
    connect(this, &QPlainTextEdit::updateRequest, this, [this] { numbers_->update(); });
    layoutNumbers();
}

/// 按当前布局计算行号栏位置并更新编辑区边距。
void PythonEditor::layoutNumbers()
{
    const int digits = qMax(2, QString::number(blockCount()).size());
    const int gutter = digits * fontMetrics().horizontalAdvance('9') + 14;
    if (viewportMargins().left() != gutter)
        setViewportMargins(gutter, 0, 0, 0);
    const auto view = viewport()->geometry();
    numbers_->setGeometry(view.x() - gutter, view.y(), gutter, view.height());
}

/// 编辑器尺寸变化时重新布局行号栏。
/// @param event Qt 尺寸变化事件。
void PythonEditor::resizeEvent(QResizeEvent *event)
{
    QPlainTextEdit::resizeEvent(event);
    layoutNumbers();
}

/// 在行号栏绘制事件中绘制可见文本块的行号。
/// @param object 被监视的控件。
/// @param event 收到的 Qt 事件。
bool PythonEditor::eventFilter(QObject *object, QEvent *event)
{
    if (object != numbers_ || event->type() != QEvent::Paint)
        return QPlainTextEdit::eventFilter(object, event);
    QPainter painter(numbers_);
    painter.fillRect(numbers_->rect(), QColor("#1a2531"));
    const int current = textCursor().blockNumber();
    // 从首个可见块开始，长脚本滚动时只绘制屏内行号。
    for (auto block = firstVisibleBlock(); block.isValid(); block = block.next())
    {
        const int top = qRound(blockBoundingGeometry(block).translated(contentOffset()).top());
        if (top >= numbers_->height())
            break;
        painter.setPen(QColor(block.blockNumber() == current ? "#92d5ff" : "#849bb0"));
        painter.drawText(0, top, numbers_->width() - 7, fontMetrics().height(), Qt::AlignRight | Qt::AlignVCenter,
                         QString::number(block.blockNumber() + 1));
    }
    return true;
}

/// 处理多行执行快捷键、缩进和默认文本编辑。
/// @param event Qt 按键事件。
void PythonEditor::keyPressEvent(QKeyEvent *event)
{
    if (isReadOnly())
    {
        QPlainTextEdit::keyPressEvent(event);
        return;
    }
    if (enter(event) && event->modifiers().testFlag(Qt::ControlModifier))
    {
        submit();
        return;
    }
    auto cursor = textCursor();
    if (event->key() == Qt::Key_Tab && event->modifiers() == Qt::NoModifier && !cursor.hasSelection())
    {
        insertPlainText(QString(4 - cursor.positionInBlock() % 4, ' '));
        return;
    }
    if (enter(event) && event->modifiers() == Qt::NoModifier && !cursor.hasSelection())
    {
        const auto prefix = cursor.block().text().left(cursor.positionInBlock());
        int count = 0;
        while (count < prefix.size() && prefix[count].isSpace())
            ++count;
        auto indent = prefix.left(count);
        if (prefix.trimmed().endsWith(':'))
            indent += "    ";
        insertPlainText("\n" + indent);
        return;
    }
    QPlainTextEdit::keyPressEvent(event);
}

} // namespace agentcad::ui
