#include "assistant/assistant_panel.h"
#include "assistant/panel_widgets.h"
#include "workspace/workspace.h"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QKeyEvent>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QSpinBox>
#include <QTabBar>
#include <QTabWidget>
#include <QTextBlockFormat>
#include <QTextEdit>
#include <QVBoxLayout>
#include <algorithm>

namespace agentcad
{
using namespace assistant_ui;
using State = AssistantWorkflow::State;

/// 构建 AI 助手对话、方案预览和设置面板。
/// @param window 拥有面板和当前图纸的工作区。
/// @param preferences 工作区配置文件路径。
AssistantPanel::AssistantPanel(Workspace &window, const QString &preferences)
    // 助手每次取目标时读取工作区当前标签，后续由流程对象校验是否仍是原图纸。
    : window_(window), keys_(preferences), flow_(window.scripts, [this] { return window_.current(); })
{
    setMinimumSize(350, 420);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(12, 10, 12, 12);
    layout->setSpacing(10);
    auto *header = new QHBoxLayout;
    target_ = label({});
    target_->setStyleSheet("color:#a4d9ff;font-weight:600");
    target_->setWordWrap(false);
    auto *reset = button("new", "新对话");
    reset->setToolTip("清除本次聊天、对象引用和未确认方案");
    auto *settings = button("settings", "设置");
    header->addWidget(target_, 1);
    header->addWidget(reset);
    header->addWidget(settings);
    layout->addLayout(header);
    tabs_ = new QTabWidget;
    tabs_->setObjectName("ai.tabs");
    tabs_->setDocumentMode(true);
    layout->addWidget(tabs_, 1);
    auto *job = new QWidget;
    auto *box = new QVBoxLayout(job);
    box->setContentsMargins(0, 0, 0, 0);
    box->setSpacing(8);
    tabs_->addTab(job, "对话");

    welcome_ = new QWidget;
    auto *intro = new QVBoxLayout(welcome_);
    intro->setContentsMargins(12, 10, 12, 10);
    intro->setSpacing(10);
    intro->addStretch(1);
    auto *title = label("想对这张图做什么？");
    title->setObjectName("ai.welcomeTitle");
    title->setStyleSheet("font-size:19px;font-weight:600;color:#e6f3ff");
    intro->addWidget(title);
    auto *hint = label("可以直接提问，或先选中对象再说怎么改。\n改图前会先给你看方案。");
    hint->setObjectName("ai.welcomeHint");
    hint->setStyleSheet("color:#a3b8cb");
    intro->addWidget(hint);
    intro->addSpacing(6);
    auto *examples = new QWidget;
    auto *prompts = new QVBoxLayout(examples);
    prompts->setContentsMargins(0, 0, 0, 0);
    for (const QString &text : {"图纸概况", "画圆，圆心 (50, 30)，半径 15", "把这个圆的半径减半"})
    {
        auto *sample = button("example", text);
        sample->setStyleSheet(
            "QPushButton{text-align:left;color:#b8dcf7;background:#253648;border:1px solid #385068;padding:9px 12px;border-radius:5px;}"
            "QPushButton:hover{background:#304a63;border-color:#6ebdfa;}");
        connect(sample, &QPushButton::clicked, this,
                // 把示例问题填入输入框，用户可修改后发送。
                [this, text]
                {
                    task_->setPlainText(text);
                    task_->moveCursor(QTextCursor::End);
                    task_->setFocus();
                });
        prompts->addWidget(sample);
    }
    intro->addWidget(examples);
    intro->addStretch(2);
    box->addWidget(welcome_, 1);

    output_ = new QTextEdit;
    output_->setObjectName("ai.output");
    output_->setReadOnly(true);
    output_->setAccessibleName("对话记录");
    output_->setAcceptRichText(false);
    output_->setFrameShape(QFrame::NoFrame);
    output_->setStyleSheet("background:#1b2633; border-radius:6px; padding:3px 6px;");
    output_->document()->setDocumentMargin(8);
    output_->document()->setMaximumBlockCount(2000);
    box->addWidget(output_, 1);
    output_->hide();

    task_ = new QPlainTextEdit;
    task_->setObjectName("ai.task");
    task_->setPlaceholderText("提问或描述想做的修改…");
    task_->setStyleSheet("QPlainTextEdit{background:#15202c;color:#edf5ff;padding:8px;border:1px solid #425670;border-radius:6px;}"
                         "QPlainTextEdit:focus{border-color:#65bbfa;}");
    task_->setTabChangesFocus(true);
    task_->setFixedHeight(76);
    task_->setAccessibleName("对话输入");
    task_->installEventFilter(this);
    box->addWidget(task_);
    auto *actions = new QHBoxLayout;
    status_ = label("Enter 发送  ·  Shift + Enter 换行");
    status_->setObjectName("ai.status");
    status_->setStyleSheet("color:#adbed0;font-size:12px;");
    auto *recall = button("recall", "上句");
    recall->setToolTip("将上一条输入放回编辑框，可修改后重发");
    recall->hide();
    send_ = button("send", "发送");
    send_->setStyleSheet("QPushButton{background:#206baa;color:#ffffff;border-color:#428bc9;padding:6px 18px;font-weight:600;}"
                         "QPushButton:hover{background:#277bc0;}");
    locate_ = button("locate", "定位预览");
    locate_->setToolTip("居中显示预览，只改变视图");
    cancel_ = button("cancel", "取消");
    confirm_ = button("confirm", "确认执行");
    confirm_->setStyleSheet("QPushButton{background:#13745f;color:white;padding:6px 12px;font-weight:600;} QPushButton:hover{background:#15846b;}");
    confirm_->setMinimumWidth(98);
    actions->addWidget(status_, 1);
    for (auto *item : {recall, cancel_, locate_, confirm_, send_})
        actions->addWidget(item);
    box->addLayout(actions);

    tabs_->addTab(settingsPage(preferences), "设置");
    tabs_->tabBar()->hide();
    // 把工作流状态同步到消息区和操作按钮。
    // 参数 state 为工作流当前状态，message 为供状态切换时显示的文字。
    flow_.notify = [this, recall](State state, const QString &message)
    {
        const bool idle = state == State::Idle, preview = state == State::Preview;
        if (!message.isEmpty() && (idle || preview))
            appendMessage(preview ? "待确认" : "助手", message, preview ? QColor("#7be8ba") : QColor("#8acaff"));
        send_->setVisible(idle);
        send_->setEnabled(idle);
        recall->setVisible(idle && !lastTask_.isEmpty());
        confirm_->setVisible(preview);
        confirm_->setEnabled(preview && tabs_->currentIndex() == 0);
        locate_->setVisible(flow_.hasOverlay());
        const bool canCancel = preview || state == State::Waiting;
        cancel_->setVisible(canCancel);
        cancel_->setEnabled(canCancel);
        test_->setEnabled(idle);
        testTools_->setEnabled(idle && !testing_);
        status_->setText(idle      ? (chatOnly_->isChecked() ? "仅对话  ·  不读取图纸" : "Enter 发送  ·  Shift + Enter 换行")
                         : preview ? "尚未写入"
                                   : message);
    };
    // 把未发送的任务带回输入框，并引导用户检查网关授权。
    flow_.configure = [this]
    {
        task_->setPlainText(lastTask_);
        settings_->setCurrentIndex(0);
        tabs_->setCurrentIndex(1);
        testResult_->setText("请核对网关并勾选发送授权，返回对话后重试。");
    };
    flow_.trace = [this](AssistantWorkflow::Trace kind, const QString &name, const QString &message)
    {
        const bool applied = kind == AssistantWorkflow::Trace::Applied;
        if (kind != AssistantWorkflow::Trace::Optional || showTools_->isChecked())
            appendMessage(applied ? "已执行并复核" : "工具 · " + name, message, applied ? QColor("#7be8ba") : QColor("#d5b8ff"));
    };
    connect(tabs_, &QTabWidget::currentChanged, this,
            // 切换对话与设置页面时同步确认、取消和连接测试状态。
            // 参数 index 为切换后的标签索引。
            [this, settings, reset](int index)
            {
                // 确认只在能看到方案的对话页生效，切到设置仅允许查看或放弃。
                confirm_->setEnabled(index == 0 && flow_.state() == State::Preview);
                settings->setText(index == 0 ? "设置" : "返回对话");
                reset->setVisible(index == 0);
                if (index == 0)
                    stopTest();
            });
    connect(settings, &QPushButton::clicked, this,
            // 在对话和设置之间切换，回到对话时恢复输入焦点。
            [this]
            {
                if (tabs_->currentIndex() == 0)
                    tabs_->setCurrentIndex(1);
                else
                    focusTask();
            });
    connect(reset, &QPushButton::clicked, this,
            // 清空当前对话，再把焦点还给任务输入框。
            [this]
            {
                resetChat();
                focusTask();
            });
    connect(recall, &QPushButton::clicked, this,
            // 仅在输入框为空时取回上次任务，方便用户继续修改。
            [this]
            {
                if (task_->toPlainText().trimmed().isEmpty())
                    task_->setPlainText(lastTask_);
                task_->moveCursor(QTextCursor::End);
                task_->setFocus();
            });
    connect(chatOnly_, &QCheckBox::toggled, this,
            // 切换对话模式时清掉上一模式的上下文和界面内容。
            // 参数 chat 为是否进入仅对话模式。
            [this, examples, title, hint](bool chat)
            {
                cancel();
                flow_.resetConversation();
                settings_->setTabEnabled(1, !chat);
                allowMutations_->setEnabled(!chat);
                shareDetails_->setEnabled(!chat);
                examples->setVisible(!chat);
                title->setText(chat ? "有什么想了解的？" : "想对这张图做什么？");
                hint->setText(chat ? "仅对话模式不会读取或修改图纸。" : "可以直接提问，或先选中对象再说怎么改。\n改图前会先给你看方案。");
                task_->setPlaceholderText(chat ? "输入问题…" : "提问或描述想做的修改…");
                output_->clear();
                output_->hide();
                welcome_->show();
                lastTask_.clear();
                sync();
                flow_.notify(State::Idle, {});
            });
    // 发送按钮启动允许调用模型的助手流程。
    connect(send_, &QPushButton::clicked, this, [this] { start(); });
    connect(confirm_, &QPushButton::clicked, this,
            // 由工作流校验预览和图纸状态后提交方案，随后恢复输入焦点。
            [this]
            {
                flow_.confirm();
                task_->setFocus();
            });
    // 把当前画布定位到待确认方案涉及的区域。
    connect(locate_, &QPushButton::clicked, this, [this] { flow_.locatePreview(); });
    connect(cancel_, &QPushButton::clicked, this, &AssistantPanel::cancel);
    connect(task_, &QPlainTextEdit::textChanged, this,
            // 用户改写任务时废弃原方案，并按输入框内容更新恢复上次任务的按钮。
            [this, recall]
            {
                cancel();
                recall->setEnabled(task_->toPlainText().trimmed().isEmpty());
            });
    load(QApplication::applicationDirPath() + "/knowledge/hole_rules.json");
    flow_.notify(State::Idle, {});
    sync();
}

/// 处理任务输入框的发送快捷键，并转发其余事件。
/// @param watched 收到事件的 Qt 对象。
/// @param event 输入或其他 Qt 事件。
bool AssistantPanel::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == task_ && event->type() == QEvent::KeyPress)
    {
        auto *key = static_cast<QKeyEvent *>(event);
        if ((key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) && !(key->modifiers() & Qt::ShiftModifier))
        {
            if (!key->isAutoRepeat() && flow_.state() == State::Idle)
                start();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

/// 向对话输出追加带角色和颜色的纯文本消息。
/// @param speaker 说话角色的显示名称。
/// @param text 消息正文。
/// @param color 角色标签颜色。
void AssistantPanel::appendMessage(const QString &speaker, const QString &text, const QColor &color)
{
    welcome_->hide();
    output_->show();
    // 始终插入纯文本。模型的 HTML、链接和代码都不会被富文本控件解释或加载。
    QTextCursor cursor(output_->document());
    cursor.movePosition(QTextCursor::End);
    QTextBlockFormat heading;
    heading.setTopMargin(cursor.atStart() ? 2 : 16);
    if (!cursor.atStart())
        cursor.insertBlock(heading);
    QTextCharFormat tag;
    tag.setForeground(color);
    tag.setFontWeight(QFont::DemiBold);
    cursor.insertText(speaker, tag);
    QTextBlockFormat para;
    para.setTopMargin(4);
    para.setLineHeight(130, QTextBlockFormat::ProportionalHeight);
    QTextCharFormat body;
    body.setForeground(QColor("#e1ecf7"));
    cursor.insertBlock(para);
    cursor.insertText(text.trimmed(), body);
    output_->setTextCursor(cursor);
    output_->ensureCursorVisible();
}

/// 收集任务、知识规则和 Agent 配置，启动模型驱动工作流。
void AssistantPanel::start()
{
    if (flow_.state() != State::Idle)
        return;
    const auto task = task_->toPlainText().trimmed();
    if (task.isEmpty() || task.size() > 2000)
    {
        status_->setText("请输入 1 至 2000 个字符。");
        task_->setFocus();
        return;
    }
    stopTest();
    QJsonObject rule;
    if (!chatOnly_->isChecked() && source_->currentIndex() >= 0)
    {
        const auto &entry = entries_.at(source_->currentIndex());
        rule = entry.rule;
        rule["citation"] = entry.citation();
        if (scope_->currentIndex() == 1)
            rule["scope"] = "selection";
    }
    lastTask_ = task;
    task_->clear();
    focusTask();
    appendMessage("你", task, QColor("#acbbce"));
    AssistantWorkflow::ConnectionProvider provider;
    // 每次准备模型请求时读取当前助手连接设置。
    provider = [this] { return connection(); };
    flow_.start(rule, task, provider,
                {consent_->isChecked(), chatOnly_->isChecked(), allowMutations_->isChecked(), shareDetails_->isChecked(), maxTurns_->value()});
}

/// 取消连接测试和当前助手任务，清理预览。
void AssistantPanel::cancel()
{
    stopTest();
    flow_.cancel("已取消，图纸未修改。");
}

/// 重置本地会话上下文，清空输入与输出并恢复欢迎区。
void AssistantPanel::resetChat()
{
    stopTest();
    flow_.resetConversation();
    lastTask_.clear();
    task_->clear();
    output_->clear();
    output_->hide();
    welcome_->show();
    flow_.notify(State::Idle, {});
}

/// 使面板与当前文档、选集及工作流状态同步。
void AssistantPanel::sync()
{
    auto *page = window_.current();
    if (bound_ != page)
    {
        resetChat();
        bound_ = page;
    }
    if (chatOnly_->isChecked())
    {
        target_->setText("仅对话");
        target_->setToolTip("不读取或修改图纸");
        flow_.sync();
        return;
    }
    const auto name = page ? page->title : QString("未打开图纸");
    target_->setToolTip(name);
    target_->setText(target_->fontMetrics().elidedText(name, Qt::ElideMiddle, std::max(90, width() - 235)) +
                     (page && !page->session.selection().empty() ? QString("   ·   已选 %1").arg(page->session.selection().size()) : QString()));
    flow_.sync();
}

/// 切换到对话页并聚焦任务输入框。
void AssistantPanel::focusTask()
{
    tabs_->setCurrentIndex(0);
    task_->setFocus();
}
} // namespace agentcad
