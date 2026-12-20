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
const QString taskHint = "例如，在零件层画一个圆，圆心 (50, 30)，半径 15。也可以检查孔位并生成孔位表。";
const QString resultHint = "点“发送给模型”可按描述画圆，无需选孔位规则。“本地预览”只处理孔位。所有写入均需确认。";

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
    chatOnly_ = new QCheckBox("仅对话 · 不读取或修改图纸");
    chatOnly_->setObjectName("ai.chatOnly");
    box->addWidget(chatOnly_);
    auto *holes = new QWidget;
    auto *options = new QVBoxLayout(holes);
    options->setContentsMargins(0, 0, 0, 0);
    options->setSpacing(box->spacing());
    auto *pick = new QHBoxLayout;
    source_ = new QComboBox;
    source_->setObjectName("ai.knowledge");
    source_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    pick->addWidget(source_, 1);
    auto *search = button("retrieve", "检索");
    auto *open = button("load", "载入知识库");
    pick->addWidget(search);
    pick->addWidget(open);
    options->addLayout(pick);
    scope_ = new QComboBox;
    scope_->setObjectName("ai.scope");
    scope_->addItems({"按知识库范围", "仅检查手选圆"});
    options->addWidget(scope_);
    rule_ = label({});
    rule_->setStyleSheet("color:#b4c9df;background:#1b2632;padding:7px;");
    options->addWidget(rule_);
    box->addWidget(holes);
    task_ = new QPlainTextEdit;
    task_->setObjectName("ai.task");
    task_->setPlaceholderText(taskHint);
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
    output_->setPlaceholderText(resultHint);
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
    auto *locate = button("locate", "定位预览");
    locate->setToolTip("居中显示待确认的圆，只改变视图");
    locate->hide();
    connect(locate, &QPushButton::clicked, this, [this] { flow_.locateCircle(); });
    footer->addWidget(cancel_);
    footer->addWidget(locate);
    footer->addWidget(confirm_, 1);
    layout->addLayout(footer);
    cancel_->setEnabled(false);
    confirm_->setEnabled(false);

    using State = AssistantWorkflow::State;
    // 确认绘圆时只展示本次任务，避免把孔位规则误认为圆的尺寸约束。
    const auto showHoles = [this, holes](bool visible)
    {
        holes->setVisible(visible);
        localIntent_->setVisible(visible);
        local_->setVisible(visible);
    };
    flow_.notify = [this, locate, showHoles](State state, const QString &message)
    {
        locate->setVisible(flow_.circlePreview());
        showHoles(!chatOnly_->isChecked() && !flow_.circlePreview());
        if (!message.isEmpty())
            output_->appendPlainText(message);
        confirm_->setEnabled(state == State::Preview && tabs_->currentIndex() == 0);
        cancel_->setEnabled(state == State::Waiting || state == State::Preview);
        send_->setEnabled(state == State::Idle);
        local_->setEnabled(state == State::Idle);
        test_->setEnabled(state == State::Idle);
        status_->setText(flow_.circlePreview()     ? "待确认  ·  请核对圆心、半径和图层"
                         : state == State::Idle    ? "就绪  ·  查看上方结果"
                         : state == State::Waiting ? "分析中  ·  助手只读"
                         : state == State::Preview ? "待确认  ·  请核对图纸、规则和变更明细"
                                                   : "执行中  ·  正在复核");
    };
    // 只有看得见本地变更明细时才接受确认，切换到配置页不能盲点执行。
    connect(tabs_, &QTabWidget::currentChanged, this, [this](int index) { confirm_->setEnabled(index == 0 && flow_.state() == State::Preview); });
    connect(chatOnly_, &QCheckBox::toggled, this,
            [this, showHoles](bool chat)
            {
                cancel();
                output_->clear();
                showHoles(!chat);
                task_->setPlaceholderText(chat ? "直接输入问题，例如，你好" : taskHint);
                output_->setPlaceholderText(chat ? "仅发送本次问题，不附带图纸统计、规则或历史消息。" : resultHint);
            });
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
                    output_->setPlainText("没有匹配的唯一规则。绘圆和问答可直接发送，检查孔位请手选规则。");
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
        rule_->setText("检查孔位时请选择规则。绘圆和问答无需选择。");
        return;
    }
    const auto &entry = entries_[i];
    const auto &r = entry.rule;
    const bool selected = scope_->currentIndex() == 1 || r.value("scope") == "selection";
    auto text = "孔位规则  ·  " + entry.citation() +
                QString("\n%1  ·  Ø%2  ·  公差 %3  ·  最小净距 %4")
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
    if (!useModel && source_->currentIndex() < 0)
    {
        output_->setPlainText("请先选择知识库条目。");
        return;
    }
    if (useModel && !consent_->isChecked())
    {
        tabs_->setCurrentIndex(1);
        testResult_->setText("请先核对网关并勾选发送授权，再返回任务发送。");
        return;
    }
    stopTest();
    QJsonObject rule;
    if (!chatOnly_->isChecked() && source_->currentIndex() >= 0)
    {
        rule = entries_.at(source_->currentIndex()).rule;
        if (scope_->currentIndex() == 1)
            rule["scope"] = "selection";
    }
    const auto config = connection();
    flow_.start(rule, task_->toPlainText(), useModel ? &config : nullptr, localIntent_->currentData().toString(), chatOnly_->isChecked());
}

void AssistantPanel::cancel()
{
    stopTest();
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

assistant::Connection AssistantPanel::connection() const
{
    return {endpoint_->text().trimmed(), model_->text().trimmed(), key_->text().trimmed().toUtf8()};
}

void AssistantPanel::stopTest()
{
    if (!testing_)
        return;
    probe_.cancel();
    testing_ = false;
    test_->setText("测试连接");
    testResult_->setText("已取消测试。");
}

void AssistantPanel::testConnection()
{
    if (testing_)
        return stopTest();
    if (!consent_->isChecked())
    {
        testResult_->setText("请先勾选发送授权。测试仅发送固定问候，不读取图纸。");
        return;
    }
    using namespace assistant;
    const auto config = connection();
    const auto api = apiForEndpoint(resolveEndpoint(config.endpoint));
    testing_ = true;
    test_->setText("取消测试");
    testResult_->setText("正在等待网关回复…");
    auto finish = [this](const QString &message)
    {
        testing_ = false;
        test_->setText("测试连接");
        testResult_->setText(message);
    };
    try
    {
        probe_.post(config, request(config.model, "你好，请用一句简短的中文回应。", Stage::Chat, {}, api),
                    [finish](const QByteArray &body, const QString &error)
                    {
                        if (!error.isEmpty())
                            return finish(error);
                        try
                        {
                            const auto text = parse(Stage::Chat, body).message.simplified();
                            finish("连接成功 · " + text.left(80) + (text.size() > 80 ? "…" : ""));
                        }
                        catch (const std::exception &e)
                        {
                            finish(QString::fromUtf8(e.what()));
                        }
                    });
    }
    catch (const std::exception &e)
    {
        finish(QString::fromUtf8(e.what()));
    }
}

QWidget *AssistantPanel::modelTab(const QString &preferences)
{
    auto *config = new QWidget;
    auto *layout = new QVBoxLayout(config);
    layout->addWidget(label("填写网关域名、以 /v1 结尾的地址或完整接口。使用 Responses 时请填完整 /v1/responses 地址。"));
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
    endpoint_ = edit("endpoint", "接口地址", "https://网关地址");
    model_ = edit("model", "模型名", "填写网关提供的模型 ID");
    key_ = edit("key", "API 密钥", "仅本次运行有效");
    key_->setEchoMode(QLineEdit::Password);
    layout->addLayout(form);
    auto *route = label({});
    route->setObjectName("ai.route");
    route->setStyleSheet("color:#70c3ff");
    layout->addWidget(route);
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
    layout->addWidget(
        label("任务原文会发送给网关，包括你输入的坐标和图层名。仅对话不附带统计。CAD 任务最多发送两次，附带对象数量和异常统计。不会自动上传 "
              "DWG、路径、图纸文字、坐标、句柄或规则原文。"));
    consent_ = new QCheckBox("允许向当前网关发送上述内容");
    consent_->setObjectName("ai.consent");
    layout->addWidget(consent_);
    test_ = button("test", "测试连接");
    layout->addWidget(test_);
    auto *hint = label("测试将向网关发送一次固定问候，可能产生费用。");
    layout->addWidget(hint);
    testResult_ = label({});
    testResult_->setObjectName("ai.testResult");
    layout->addWidget(testResult_);
    connect(test_, &QPushButton::clicked, this, &AssistantPanel::testConnection);
    const auto showRoute = [this, route]
    {
        const auto url = assistant::resolveEndpoint(endpoint_->text());
        const auto protocol = assistant::apiForEndpoint(url) == assistant::Api::Responses ? "Responses" : "Chat Completions";
        route->setText(url.isValid() ? QString("%1  ·  POST %2").arg(protocol, url.path()) : "请填写有效的 HTTPS 地址。");
    };
    showRoute();
    connect(endpoint_, &QLineEdit::textChanged, this,
            [this, showRoute]
            {
                key_->clear();
                consent_->setChecked(false);
                testResult_->clear();
                showRoute();
            });
    connect(model_, &QLineEdit::textChanged, this,
            [this]
            {
                consent_->setChecked(false);
                testResult_->clear();
            });
    connect(key_, &QLineEdit::textChanged, testResult_, &QLabel::clear);
    connect(consent_, &QCheckBox::toggled, this,
            [this]
            {
                cancel();
                testResult_->clear();
            });
    auto *back = button("back", "返回任务");
    connect(back, &QPushButton::clicked, this, &AssistantPanel::focusTask);
    layout->addWidget(back);
    layout->addStretch();
    return config;
}
} // namespace pythonoda
