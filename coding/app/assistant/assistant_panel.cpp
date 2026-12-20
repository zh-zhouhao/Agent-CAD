#include "assistant/assistant_panel.h"
#include "workspace/workspace.h"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QTabWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace pythonoda
{
namespace
{
QLabel *label(const QString &text)
{
    auto *item = new QLabel(text);
    item->setTextFormat(Qt::PlainText);
    item->setWordWrap(true);
    item->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    return item;
}

QPushButton *button(const QString &name, const QString &title)
{
    auto *item = new QPushButton(title);
    item->setObjectName("ai." + name);
    return item;
}
} // namespace

AssistantPanel::AssistantPanel(Workspace &window, const QString &preferences)
    : window_(window), flow_(window.scripts, [this] { return window_.current(); })
{
    setMinimumSize(350, 450);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(10, 8, 10, 10);
    layout->setSpacing(7);
    target_ = label({});
    target_->setStyleSheet("color:#70c3ff;font-weight:600");
    layout->addWidget(target_);
    tabs_ = new QTabWidget;
    tabs_->setObjectName("ai.tabs");
    layout->addWidget(tabs_, 1);
    auto *job = new QWidget;
    auto *box = new QVBoxLayout(job);
    box->setContentsMargins(8, 10, 8, 8);
    box->setSpacing(7);
    tabs_->addTab(job, "任务");
    auto *pick = new QHBoxLayout;
    source_ = new QComboBox;
    source_->setObjectName("ai.knowledge");
    source_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    pick->addWidget(source_, 1);
    auto *search = button("retrieve", "检索");
    auto *open = button("load", "载入知识库");
    pick->addWidget(search);
    pick->addWidget(open);
    box->addLayout(pick);
    scope_ = new QComboBox;
    scope_->setObjectName("ai.scope");
    scope_->addItems({"按知识库范围", "仅检查手选圆"});
    box->addWidget(scope_);
    rule_ = label({});
    rule_->setStyleSheet("color:#b4c9df;background:#1b2632;padding:7px;");
    box->addWidget(rule_);
    task_ = new QPlainTextEdit;
    task_->setObjectName("ai.task");
    task_->setPlaceholderText("例如，检查当前图的孔位，修正不符合规则的孔并重新生成孔位表");
    task_->setFixedHeight(65);
    box->addWidget(task_);
    auto *actions = new QHBoxLayout;
    localIntent_ = new QComboBox;
    localIntent_->setObjectName("ai.intent");
    localIntent_->addItem("仅检查", "check");
    localIntent_->addItem("修正孔", "repair");
    localIntent_->addItem("仅制表", "table");
    localIntent_->addItem("修正并制表", "repair_table");
    localIntent_->setToolTip("仅决定本地预览的操作。模型根据任务文字提出方案。");
    actions->addWidget(localIntent_, 1);
    local_ = button("local", "本地预览");
    local_->setToolTip("按左侧模式和当前规则在本地运行，不发送任务文字");
    actions->addWidget(local_);
    send_ = button("send", "发送给模型");
    actions->addWidget(send_);
    box->addLayout(actions);
    output_ = new QPlainTextEdit;
    output_->setObjectName("ai.output");
    output_->setPlaceholderText("本地预览使用左侧模式。发送给模型将按上方自然语言任务分析。两种模式均需确认后才写图。");
    output_->setReadOnly(true);
    box->addWidget(output_, 1);
    tabs_->addTab(modelTab(preferences), "模型");
    status_ = label("就绪  ·  分析阶段只读");
    status_->setObjectName("ai.status");
    layout->addWidget(status_);
    auto *footer = new QHBoxLayout;
    cancel_ = button("cancel", "取消任务");
    confirm_ = button("confirm", "确认执行");
    confirm_->setStyleSheet("QPushButton:enabled{background:#13745f;color:white;padding:7px;font-weight:bold}");
    footer->addWidget(cancel_);
    footer->addWidget(confirm_, 1);
    layout->addLayout(footer);
    cancel_->setEnabled(false);
    confirm_->setEnabled(false);

    using State = AssistantWorkflow::State;
    flow_.notify = [this](State state, const QString &message)
    {
        if (!message.isEmpty())
            output_->appendPlainText(message);
        confirm_->setEnabled(state == State::Preview && tabs_->currentIndex() == 0);
        cancel_->setEnabled(state == State::Waiting || state == State::Preview);
        send_->setEnabled(state == State::Idle);
        local_->setEnabled(state == State::Idle);
        status_->setText(state == State::Idle      ? "就绪  ·  查看上方结果"
                         : state == State::Waiting ? "分析中  ·  助手只读"
                         : state == State::Preview ? "待确认  ·  请核对图纸、规则和变更明细"
                                                   : "执行中  ·  正在复核");
    };
    // 只有看得见本地变更明细时才接受确认，切换到配置页不能盲点执行。
    connect(tabs_, &QTabWidget::currentChanged, this, [this](int index) { confirm_->setEnabled(index == 0 && flow_.state() == State::Preview); });
    connect(send_, &QPushButton::clicked, this, [this] { start(true); });
    connect(local_, &QPushButton::clicked, this, [this] { start(false); });
    connect(confirm_, &QPushButton::clicked, this, [this] { flow_.confirm(); });
    connect(cancel_, &QPushButton::clicked, this, &AssistantPanel::cancel);
    connect(task_, &QPlainTextEdit::textChanged, this, &AssistantPanel::cancel);
    for (auto *combo : {source_, scope_, localIntent_})
        connect(combo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
                [this]
                {
                    cancel();
                    describe();
                });
    connect(open, &QPushButton::clicked, this,
            [this]
            {
                cancel();
                auto file = QFileDialog::getOpenFileName(this, "选择孔位知识库", QApplication::applicationDirPath() + "/knowledge", "JSON (*.json)");
                if (!file.isEmpty())
                    load(file);
            });
    connect(search, &QPushButton::clicked, this,
            [this]
            {
                cancel();
                const int index = assistant::retrieve(entries_, task_->toPlainText());
                source_->setCurrentIndex(index);
                if (index < 0)
                    output_->setPlainText("没有唯一匹配的条目，请从列表手动选择规则。");
            });
    load(QApplication::applicationDirPath() + "/knowledge/hole_rules.json");
    sync();
}

void AssistantPanel::load(const QString &path)
{
    cancel();
    source_->clear();
    source_->setToolTip({});
    entries_.clear();
    try
    {
        entries_ = assistant::readKnowledge(path);
        for (const auto &entry : entries_)
            source_->addItem(entry.title + "  ·  " + entry.id);
        source_->setToolTip(path);
        output_->clear();
    }
    catch (const std::exception &error)
    {
        output_->setPlainText(QString::fromUtf8(error.what()));
    }
    describe();
}

void AssistantPanel::describe()
{
    const int i = source_->currentIndex();
    if (i < 0 || i >= entries_.size())
    {
        rule_->setText("请选择适用的知识库条目");
        return;
    }
    const auto &entry = entries_[i];
    const auto &r = entry.rule;
    const bool selected = scope_->currentIndex() == 1 || r.value("scope") == "selection";
    auto text = entry.citation() + QString("\n%1  ·  Ø%2  ·  公差 %3  ·  最小净距 %4")
                                       .arg(selected ? "手选圆" : "图层 " + r.value("layer").toString())
                                       .arg(r.value("diameter").toDouble(), 0, 'g', 15)
                                       .arg(r.value("tolerance").toDouble(), 0, 'g', 15)
                                       .arg(r.value("gap").toDouble(), 0, 'g', 15);
    if (r.value("layout").toBool())
        text += QString("\n%1 孔均布  ·  PCD %2  ·  圆心 (%3, %4)  ·  首孔 %5°")
                    .arg(r.value("count").toInt())
                    .arg(r.value("pitch").toDouble(), 0, 'g', 15)
                    .arg(r.value("cx").toDouble(), 0, 'g', 15)
                    .arg(r.value("cy").toDouble(), 0, 'g', 15)
                    .arg(r.value("angle").toDouble(), 0, 'g', 15);
    else
        text += "\n仅检查直径与净距，不校正中心位置";
    rule_->setText(text);
}

void AssistantPanel::start(bool useModel)
{
    output_->clear();
    if (source_->currentIndex() < 0)
    {
        output_->setPlainText("请先选择知识库条目。");
        return;
    }
    if (useModel && !consent_->isChecked())
    {
        tabs_->setCurrentIndex(1);
        return;
    }
    auto r = entries_.at(source_->currentIndex()).rule;
    if (scope_->currentIndex() == 1)
        r["scope"] = "selection";
    assistant::Connection connection{endpoint_->text().trimmed(), model_->text().trimmed(), key_->text().toUtf8()};
    flow_.start(r, task_->toPlainText(), useModel ? &connection : nullptr, localIntent_->currentData().toString());
}

void AssistantPanel::cancel()
{
    flow_.cancel("任务已取消，未写入图纸。");
}

void AssistantPanel::sync()
{
    auto *page = window_.current();
    if (bound_ != page)
    {
        // 不把上一张图的输入、方案明细或确认权带进另一个标签页。
        cancel();
        task_->clear();
        output_->clear();
        bound_ = page;
    }
    target_->setText(page ? "目标图纸   /   " + page->title : "请先打开图纸");
    flow_.sync();
}

void AssistantPanel::focusTask()
{
    tabs_->setCurrentIndex(0);
    task_->setFocus();
}

QWidget *AssistantPanel::modelTab(const QString &preferences)
{
    auto *config = new QWidget;
    auto *layout = new QVBoxLayout(config);
    layout->addWidget(label("自建网关  ·  Chat Completions\n请使用支持 JSON 对象响应的兼容接口。"));
    auto *form = new QFormLayout;
    auto edit = [&](const QString &id, const QString &name, const QString &hint)
    {
        auto *field = new QLineEdit;
        field->setObjectName("ai." + id);
        field->setPlaceholderText(hint);
        form->addRow(name, field);
        connect(field, &QLineEdit::textChanged, this, &AssistantPanel::cancel);
        return field;
    };
    endpoint_ = edit("endpoint", "接口地址", "https://网关地址/v1/chat/completions");
    model_ = edit("model", "模型名", "填写网关提供的模型 ID");
    key_ = edit("key", "API 密钥", "仅本次运行有效");
    key_->setEchoMode(QLineEdit::Password);
    layout->addLayout(form);
    auto *save = button("save", "记住地址和模型名");
    save->setEnabled(!preferences.isEmpty());
    layout->addWidget(save);
    auto *notice = label("密钥不会保存。修改接口地址后须重新输入。仅回环 IP 允许 HTTP。");
    layout->addWidget(notice);
    if (!preferences.isEmpty())
    {
        QSettings settings(preferences, QSettings::IniFormat);
        settings.setIniCodec("UTF-8");
        endpoint_->setText(settings.value("assistant/endpoint").toString());
        model_->setText(settings.value("assistant/model").toString());
    }
    connect(save, &QPushButton::clicked, this,
            [this, preferences, notice]
            {
                const QUrl url(endpoint_->text().trimmed(), QUrl::StrictMode);
                if (!assistant::validEndpoint(url) || model_->text().trimmed().isEmpty())
                {
                    notice->setText("请填写模型名和完整 HTTPS 接口地址，去掉凭据和查询串。仅回环 IP 允许 HTTP。");
                    return;
                }
                QSettings settings(preferences, QSettings::IniFormat);
                settings.setIniCodec("UTF-8");
                settings.setValue("assistant/endpoint", endpoint_->text().trimmed());
                settings.setValue("assistant/model", model_->text().trimmed());
                settings.sync();
                notice->setText(settings.status() == QSettings::NoError ? "已保存地址和模型名。密钥仅本次运行有效。" : "配置写入失败。");
            });
    layout->addSpacing(15);
    layout->addWidget(label("点击发送后，最多两次向该地址发送任务原文、实体类型数量和异常统计。不会自动上传 "
                            "DWG、文件路径、文字、坐标、图元句柄或知识库原文。请勿在任务中输入敏感内容。"));
    consent_ = new QCheckBox("允许向当前网关发送上述内容");
    consent_->setObjectName("ai.consent");
    layout->addWidget(consent_);
    connect(endpoint_, &QLineEdit::textChanged, this,
            [this]
            {
                key_->clear();
                consent_->setChecked(false);
            });
    connect(model_, &QLineEdit::textChanged, this, [this] { consent_->setChecked(false); });
    connect(consent_, &QCheckBox::toggled, this, &AssistantPanel::cancel);
    auto *back = button("back", "返回任务");
    connect(back, &QPushButton::clicked, this, &AssistantPanel::focusTask);
    layout->addWidget(back);
    layout->addStretch();
    return config;
}
} // namespace pythonoda
