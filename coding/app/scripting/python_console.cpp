#include "scripting/python_console.h"
#include "scripting/script_controller.h"
#include "ui/icons.h"
#include "ui/python_editor.h"
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QSplitter>
#include <QTextBlock>
#include <QTextCursor>
#include <QVBoxLayout>
#include <functional>

namespace agentcad
{
using ui::configureCode;

class ConsolePage final : public QWidget
{
public:
    /// 创建与一张图纸绑定的 Python 控制台页面。
    /// @param canvas 页面对应的画布。
    /// @param scripts 执行脚本和命令的控制器。
    ConsolePage(Canvas &canvas, ScriptController &scripts) : canvas_(canvas), scripts_(scripts)
    {
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(0);
        auto *split = new QSplitter(Qt::Vertical);
        split->setChildrenCollapsible(false);
        layout->addWidget(split);

        auto *top = new QWidget;
        auto *console = new QVBoxLayout(top);
        console->setSpacing(0);
        console->setContentsMargins(0, 0, 0, 0);
        auto *heading = new QHBoxLayout;
        heading->setSpacing(8);
        heading->setContentsMargins(10, 5, 8, 5);
        auto *state = new QLabel("●  Python 3.13");
        state->setStyleSheet("color:#75dfbd; font-weight:600;");
        heading->addWidget(state);
        title_ = new QLabel;
        title_->setObjectName("muted");
        title_->setTextFormat(Qt::PlainText);
        title_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        heading->addWidget(title_, 1);
        auto *clear = new QPushButton("清空输出");
        clear->setObjectName("pythonClear");
        clear->setToolTip("保留变量、历史和编辑器内容");
        auto *reset = new QPushButton("重置变量");
        reset->setObjectName("pythonReset");
        reset->setToolTip("清除本图的控制台变量，保留图形、输入历史和编辑器内容");
        heading->addWidget(clear);
        heading->addWidget(reset);
        console->addLayout(heading);
        output_ = new QPlainTextEdit;
        configureCode(output_);
        output_->setObjectName("pythonOutput");
        output_->setAccessibleName("Python 交互记录");
        output_->setReadOnly(true);
        output_->setLineWrapMode(QPlainTextEdit::WidgetWidth);
        output_->setMaximumBlockCount(1800);
        output_->setMinimumHeight(62);
        console->addWidget(output_, 1);
        auto *inputRow = new QHBoxLayout;
        inputRow->setSpacing(7);
        inputRow->setContentsMargins(11, 5, 8, 5);
        auto *prompt = new QLabel(">>>");
        prompt->setStyleSheet("color:#65caff; font: bold 11pt Consolas;");
        inputRow->addWidget(prompt);
        input_ = new ui::PythonPrompt;
        inputRow->addWidget(input_, 1);
        auto *send = new QPushButton("执行");
        send->setObjectName("pythonSend");
        send->setToolTip("提交单行输入 (Enter)");
        inputRow->addWidget(send);
        console->addLayout(inputRow);
        split->addWidget(top);

        auto *bottom = new QWidget;
        auto *code = new QVBoxLayout(bottom);
        code->setContentsMargins(0, 0, 0, 0);
        code->setSpacing(0);
        auto *actions = new QHBoxLayout;
        actions->setSpacing(12);
        actions->setContentsMargins(10, 5, 8, 5);
        actions->addWidget(new QLabel("多行编辑器"));
        auto *hint = new QLabel("Ctrl+Enter 运行");
        hint->setObjectName("muted");
        actions->addWidget(hint);
        actions->addStretch();
        run_ = new QPushButton(ui::icon(ui::Glyph::Run), "运行全部");
        run_->setObjectName("pythonRun");
        run_->setToolTip("有选区时仅执行选中的代码，整次编辑可一步撤销");
        actions->addWidget(run_);
        code->addLayout(actions);
        editor_ = new ui::PythonEditor;
        editor_->setObjectName("pythonEditor");
        editor_->setAccessibleName("Python 多行代码");
        editor_->setPlaceholderText("在这里粘贴可信的 Python 代码，或直接编写…\n\nfor x in range(0, 100, 20):\n    cad.draw.circle((x, 0), 5)");
        editor_->setMinimumHeight(76);
        code->addWidget(editor_, 1);
        split->addWidget(bottom);
        split->setSizes({280, 240});
        auto *status = new QHBoxLayout;
        status->setContentsMargins(10, 4, 10, 4);
        result_ = new QLabel;
        status->addWidget(result_, 1);
        position_ = new QLabel;
        position_->setObjectName("muted");
        status->addWidget(position_);
        layout->addLayout(status);
        setStyleSheet(R"qss(
QPushButton { padding:3px 8px; }
QPushButton#pythonRun { background:#195f56; border-color:#268778; color:white; }
QPushButton#pythonRun:hover { background:#23786a; }
QPlainTextEdit#pythonPrompt, QPlainTextEdit#pythonEditor { background:#151e29; color:#e7eff9; border:1px solid #36495d; padding:3px 5px; }
QPlainTextEdit#pythonPrompt:focus, QPlainTextEdit#pythonEditor:focus { border-color:#61bdf5; }
QPlainTextEdit#pythonOutput { background:#192431; padding:3px 8px; }
)qss");
        // 把命令输入框的提交事件接到控制台单行执行入口。
        input_->submit = [this] { submitLine(); };
        // 按方向切换控制台输入历史。
        // 参数 delta 为在历史中的移动方向。
        input_->recall = [this](int delta) { recall(delta); };
        // 把输入框内容送到多行编辑器。
        // 参数 source 为要移动的源码文字。
        input_->transfer = [this](const QString &source) { transfer(source); };
        // 把编辑器的提交事件接到多行执行入口。
        editor_->submit = [this] { submitBlock(); };
        // 点击提交按钮时执行控制台单行输入。
        connect(send, &QPushButton::clicked, this, [this] { submitLine(); });
        // 点击运行按钮时执行编辑器代码。
        connect(run_, &QPushButton::clicked, this, [this] { submitBlock(); });
        connect(clear, &QPushButton::clicked, output_, &QPlainTextEdit::clear);
        connect(reset, &QPushButton::clicked, this,
                // 清除当前图纸的 Python 控制台会话变量，并显示执行结果。
                [this]
                {
                    try
                    {
                        scripts_.forgetConsole(canvas_);
                        append("已重置当前图纸的控制台变量。", "#9eb3c9");
                        statusText("会话已重置");
                    }
                    catch (const std::exception &e)
                    {
                        append(QString::fromUtf8(e.what()), "#ff998a");
                    }
                });
        // 光标移动时刷新控制台编辑器状态。
        connect(editor_, &QPlainTextEdit::cursorPositionChanged, this, [this] { syncEditor(); });
        // 选区变化时刷新控制台编辑器状态。
        connect(editor_, &QPlainTextEdit::selectionChanged, this, [this] { syncEditor(); });
        syncEditor();
        append("已导入 cad    ·    单行和多行共用当前图纸的变量", "#9eb3c9");
        statusText("就绪");
    }

    /// 用绑定图纸的最新标题更新控制台页。
    void syncTitle()
    {
        title_->setText("图纸   " + canvas_.title);
        title_->setToolTip(canvas_.path().isEmpty() ? canvas_.title : canvas_.path());
    }

    /// 在本控制台对应的图纸上运行选定的 Python 文件。
    /// @param path Python 文件路径。
    void runFile(const QString &path)
    {
        canvas_.cancelPreview();
        append("运行脚本   " + path, "#80ccff");
        // 把脚本文件路径交给控制器运行，由外层统一显示输出和错误。
        report([&] { return scripts_.execute(canvas_, "script", path); });
    }

    /// 将焦点移到控制台单行提示区。
    void focusInput()
    {
        input_->setFocus(Qt::ShortcutFocusReason);
    }

private:
    /// 更新多行编辑器的光标位置和选区运行提示。
    void syncEditor()
    {
        auto cursor = editor_->textCursor();
        position_->setText(QString("行 %1    列 %2").arg(cursor.blockNumber() + 1).arg(cursor.positionInBlock() + 1));
        run_->setText(cursor.hasSelection() ? "运行选区" : "运行全部");
    }

    /// 刷新控制台的执行状态标签。
    /// @param text 状态文字。
    /// @param error 是否用错误颜色显示。
    void statusText(const QString &text, bool error = false)
    {
        result_->setText(text);
        result_->setStyleSheet(error ? "color:#ff998a;" : "color:#82dabd;");
    }

    /// 将一段纯文本追加到控制台输出并滚动到底部。
    /// @param text 待追加文字。
    /// @param color 输出颜色。
    void append(QString text, const QColor &color)
    {
        if (text.endsWith('\n'))
            text.chop(1);
        QTextCursor cursor(output_->document());
        cursor.movePosition(QTextCursor::End);
        if (!output_->document()->isEmpty())
            cursor.insertBlock();
        QTextCharFormat style;
        style.setForeground(color);
        cursor.insertText(text, style);
        auto *bar = output_->verticalScrollBar();
        bar->setValue(bar->maximum());
    }

    /// 前后浏览命令历史，回到末尾时恢复未发送草稿。
    /// @param delta 历史索引的相对步数。
    void recall(int delta)
    {
        if (history_.isEmpty())
            return;
        if (index_ == history_.size())
            draft_ = input_->toPlainText();
        index_ = qBound(0, index_ + delta, history_.size());
        input_->setPlainText(index_ == history_.size() ? draft_ : history_[index_]);
        input_->moveCursor(QTextCursor::End);
    }

    /// 把多行内容追加到编辑器，并选中新粘贴的部分。
    /// @param source 待转移的源文本。
    void transfer(QString source)
    {
        // 不覆盖现有的多行草稿。追加时选中新内容，Ctrl+Enter 只运行新粘贴的部分。
        if (!source.isEmpty())
        {
            auto cursor = editor_->textCursor();
            cursor.movePosition(QTextCursor::End);
            cursor.beginEditBlock();
            if (!editor_->document()->isEmpty())
                cursor.insertText("\n");
            const int start = cursor.position();
            cursor.insertText(source);
            cursor.endEditBlock();
            if (start)
                cursor.setPosition(start, QTextCursor::KeepAnchor);
            editor_->setTextCursor(cursor);
        }
        editor_->setFocus();
    }

    /// 处理单行输入，记录历史并提交，遇到多行内容则转入编辑器。
    void submitLine()
    {
        auto source = input_->toPlainText().trimmed();
        if (source.isEmpty())
            return;
        if (source.contains('\n'))
        {
            transfer(source);
            input_->clear();
            return;
        }
        if (history_.isEmpty() || history_.last() != source)
            history_.append(source);
        if (history_.size() > 200)
            history_.removeFirst();
        index_ = history_.size();
        draft_.clear();
        input_->clear();
        execute(source, false);
        focusInput();
    }

    /// 提交多行编辑器的选区或全部内容执行。
    void submitBlock()
    {
        const auto cursor = editor_->textCursor();
        const auto source = cursor.hasSelection() ? cursor.selectedText().replace(QChar::ParagraphSeparator, '\n') : editor_->toPlainText();
        if (!source.trimmed().isEmpty())
        {
            const int skipped = editor_->document()->findBlock(cursor.selectionStart()).blockNumber();
            execute(source, true, cursor.hasSelection() ? skipped : 0);
        }
        editor_->setFocus();
    }

    /// 回显本次输入，并通过控制器执行单行或多行 Python。
    /// @param source 待运行的源码。
    /// @param block 是否使用多行执行模式。
    /// @param skipped 选区前补齐的行数。
    void execute(const QString &source, bool block, int skipped = 0)
    {
        QString command = source.left(4096);
        if (source.size() > command.size())
            command += "\n…";
        append(">>> " + command.replace("\n", "\n... "), "#80ccff");
        // 只补齐选区前的换行，错误回溯和函数定义保留编辑器的行号，不执行未选中的内容。
        // 用前导换行保留源码的原始行号，再按当前模式执行。
        report([&] { return scripts_.console(canvas_, QString(skipped, '\n') + source, block); });
    }

    /// 执行操作并显示输出、图纸变更状态或异常。
    /// @param operation 返回本次输出的操作回调。
    void report(const std::function<QString()> &operation)
    {
        try
        {
            const auto before = canvas_.session.revision();
            const auto output = operation();
            if (!output.isEmpty())
                append(output, "#e4edf6");
            statusText(before == canvas_.session.revision() ? "执行完成" : "执行完成    ·    图纸已修改，可一步撤销");
        }
        catch (const std::exception &error)
        {
            append(QString::fromUtf8(error.what()), "#ff998a");
            statusText("执行失败，请查看上方错误信息", true);
        }
    }

    Canvas &canvas_;
    ScriptController &scripts_;
    QLabel *title_, *position_, *result_;
    QPlainTextEdit *output_;
    ui::PythonPrompt *input_;
    ui::PythonEditor *editor_;
    QPushButton *run_;
    QStringList history_;
    int index_ = 0;
    QString draft_;
};

/// 创建 Python 控制台页面容器及空图纸提示。
/// @param scripts 用于执行脚本的控制器。
PythonConsole::PythonConsole(ScriptController &scripts) : scripts_(scripts)
{
    setObjectName("pythonConsole");
    setMinimumSize(380, 320);
    auto *hint = new QLabel("请先新建或打开图纸");
    hint->setAlignment(Qt::AlignCenter);
    empty_ = hint;
    addWidget(hint);
}

/// 切换到指定图纸的控制台页，首次访问时创建该页。
/// @param canvas 当前画布，为空时显示提示。
void PythonConsole::bind(Canvas *canvas)
{
    if (!canvas)
    {
        setCurrentWidget(empty_);
        return;
    }
    // 每个画布有独立的控制台页面，切换标签后可恢复该图的输入草稿和输出历史。
    auto &page = pages_[canvas];
    if (!page)
    {
        page = new ConsolePage(*canvas, scripts_);
        addWidget(page);
    }
    page->syncTitle();
    setCurrentWidget(page);
}

/// 删除指定画布拥有的控制台页面。
/// @param canvas 将关闭的画布。
void PythonConsole::forget(Canvas *canvas)
{
    auto it = pages_.find(canvas);
    if (it == pages_.end())
        return;
    removeWidget(it->second);
    delete it->second;
    pages_.erase(it);
}

/// 让当前控制台页面执行选定的 Python 文件。
/// @param file Python 文件路径。
void PythonConsole::runFile(const QString &file)
{
    if (currentWidget() != empty_)
        static_cast<ConsolePage *>(currentWidget())->runFile(file);
}

/// 将当前控制台页面的命令输入框置于焦点。
void PythonConsole::focusInput()
{
    if (currentWidget() != empty_)
        static_cast<ConsolePage *>(currentWidget())->focusInput();
}
} // namespace agentcad
