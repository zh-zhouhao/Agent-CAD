#include "assistant/assistant_panel.h"
#include "assistant/panel_widgets.h"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QScrollArea>
#include <QSettings>
#include <QTabWidget>
#include <QVBoxLayout>
#include <stdexcept>

namespace agentcad
{
using namespace assistant_ui;

/// 组装知识库与模型连接设置页。
/// @param preferences 工作区配置文件路径。
QWidget *AssistantPanel::settingsPage(const QString &preferences)
{
    settings_ = new QTabWidget;
    settings_->setObjectName("ai.settingsTabs");
    settings_->setDocumentMode(true);
    settings_->setStyleSheet("QTabBar::tab {background:#243343;color:#b8cce0;padding:9px 14px;border-bottom:2px solid transparent;}"
                             "QTabBar::tab:selected {color:#ecf6ff;border-bottom:2px solid #63baf9;}");
    // 把设置页内容放进可滚动容器，再添加到设置标签栏。
    // 参数 content 为页面内容控件，title 为标签页标题。
    const auto add = [this](QWidget *content, const QString &title)
    {
        auto *scroll = new QScrollArea;
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidget(content);
        settings_->addTab(scroll, title);
    };
    add(modelTab(preferences), "模型连接");
    add(knowledgeTab(), "知识库与规则");
    return settings_;
}

/// 构建知识库选择、匹配和规则范围设置界面。
QWidget *AssistantPanel::knowledgeTab()
{
    auto *page = new QWidget;
    auto *box = new QVBoxLayout(page);
    box->setSpacing(10);
    box->addWidget(label("选择孔位检查规则"));
    auto *query = new QLineEdit;
    query->setObjectName("ai.query");
    query->setPlaceholderText("输入规则编号或关键词，如法兰、安装孔");
    query->setClearButtonEnabled(true);
    auto *pick = new QHBoxLayout;
    auto *search = button("retrieve", "检索");
    auto *open = button("load", "载入知识库");
    pick->addWidget(query, 1);
    pick->addWidget(search);
    pick->addWidget(open);
    box->addLayout(pick);
    source_ = new QComboBox;
    source_->setObjectName("ai.knowledge");
    source_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    box->addWidget(source_);
    scope_ = new QComboBox;
    scope_->setObjectName("ai.scope");
    scope_->addItems({"按知识库范围", "仅检查手选圆"});
    box->addWidget(scope_);
    rule_ = label({});
    rule_->setStyleSheet("color:#b4c9df;background:#1b2632;padding:7px;");
    box->addWidget(rule_);

    box->addWidget(label("在本机运行"));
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
    box->addLayout(actions);
    box->addWidget(label("本地检查不调用模型。结果会显示在对话中，修改需另行确认。也可以直接在对话中输入“检查孔位”。"));
    box->addStretch();
    // 通过本地入口启动任务，无需发起模型请求。
    connect(local_, &QPushButton::clicked, this, [this] { start(false); });
    connect(query, &QLineEdit::returnPressed, search, &QPushButton::click);
    for (auto *combo : {source_, scope_, localIntent_})
        connect(combo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
                // 放弃当前助手任务，刷新所选图元说明。
                [this]
                {
                    cancel();
                    describe();
                });
    connect(open, &QPushButton::clicked, this,
            // 选择新的孔位知识库文件，确认路径后加载。
            [this]
            {
                cancel();
                auto file = QFileDialog::getOpenFileName(this, "选择孔位知识库", QApplication::applicationDirPath() + "/knowledge", "JSON (*.json)");
                if (!file.isEmpty())
                    load(file);
            });
    connect(search, &QPushButton::clicked, this,
            // 用查询框或当前任务文本检索规则，并提示找不到唯一结果的情况。
            [this, query]
            {
                cancel();
                const int index = assistant::retrieve(entries_, query->text().trimmed().isEmpty() ? task_->toPlainText() : query->text());
                source_->setCurrentIndex(index);
                if (index < 0)
                    rule_->setText("没有匹配的唯一规则，请从列表中选择。");
            });
    return page;
}

/// 载入并校验本地知识库，成功时更新规则列表。
/// @param path 知识库 JSON 路径。
void AssistantPanel::load(const QString &path)
{
    cancel();
    try
    {
        // 载入失败时保留可用的旧规则，避免误把空规则当成新规则。
        auto entries = assistant::readKnowledge(path);
        source_->clear();
        entries_ = std::move(entries);
        for (const auto &entry : entries_)
            source_->addItem(entry.title + "  ·  " + entry.id);
        source_->setToolTip(path);
    }
    catch (const std::exception &error)
    {
        describe();
        rule_->setText("加载失败，原规则未变。" + QString::fromUtf8(error.what()) + "\n" + rule_->text());
        return;
    }
    describe();
}

/// 展示当前所选规则的适用范围和孔位尺寸摘要。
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

/// 组装当前连接配置，并按需取得已保存的密钥。
assistant::Connection AssistantPanel::connection() const
{
    assistant::Connection config{endpoint_->text().trimmed(), model_->text().trimmed(), key_->text().trimmed().toUtf8()};
    // 未保存的输入只供本次运行试用。已保存的密钥不回填到可编辑文本框。
    if (config.key.isEmpty() && keys_.read(config.endpoint, &config.key) == GatewayKey::State::Unavailable)
        throw std::runtime_error("无法读取 Windows 中的密钥，请重新输入密钥或检查凭据管理器。");
    return config;
}

/// 取消正在进行的连接测试并恢复测试按钮状态。
void AssistantPanel::stopTest()
{
    if (!testing_)
        return;
    probe_.cancel();
    testing_ = false;
    test_->setText("测试连接");
    testResult_->setText("已取消测试。");
}

/// 向配置的网关发送固定问候，验证连接和回复格式。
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
    testing_ = true;
    test_->setText("取消测试");
    testResult_->setText("正在等待网关回复…");
    // 结束连接测试，恢复按钮文字并显示结果。
    // 参数 message 为要显示的测试结果。
    auto finish = [this](const QString &message)
    {
        testing_ = false;
        test_->setText("测试连接");
        testResult_->setText(message);
    };
    try
    {
        const auto config = connection();
        const auto api = apiForEndpoint(resolveEndpoint(config.endpoint));
        probe_.post(config, request(config.model, "你好，请用一句简短的中文回应。", Stage::Chat, {}, api),
                    // 连接测试返回后优先呈现网络错误，成功时解析并显示简短的答复。
                    // 参数 body 为网关响应正文，error 为客户端生成的错误提示，成功时为空。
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

/// 构建模型地址、密钥、授权和连接测试界面。
/// @param preferences 读写设置的工作区配置路径。
QWidget *AssistantPanel::modelTab(const QString &preferences)
{
    auto *config = new QWidget;
    auto *layout = new QVBoxLayout(config);
    layout->addWidget(label("填写网关域名、以 /v1 结尾的地址或完整接口。使用 Responses 时请填完整 /v1/responses 地址。"));
    chatOnly_ = new QCheckBox("仅对话，不读取或修改图纸");
    chatOnly_->setObjectName("ai.chatOnly");
    layout->addWidget(chatOnly_);
    auto *form = new QFormLayout;
    // 创建设置输入框。修改内容时取消当前请求并清空对话上下文。
    // 参数 id 为对象名后缀，name 为表单标签，hint 为输入框占位提示。
    auto edit = [&](const QString &id, const QString &name, const QString &hint)
    {
        auto *field = new QLineEdit;
        field->setObjectName("ai." + id);
        field->setPlaceholderText(hint);
        form->addRow(name, field);
        connect(field, &QLineEdit::textChanged, this,
                // 连接设置变化时取消请求并重置对话，防止继续沿用原连接的上下文。
                [this]
                {
                    cancel();
                    flow_.resetConversation();
                });
        return field;
    };
    endpoint_ = edit("endpoint", "接口地址", "https://网关地址");
    model_ = edit("model", "模型名", "填写网关提供的模型 ID");
    key_ = edit("key", "API 密钥", "输入密钥");
    key_->setEchoMode(QLineEdit::Password);
    layout->addLayout(form);
    auto *route = label({});
    route->setObjectName("ai.route");
    route->setStyleSheet("color:#70c3ff");
    layout->addWidget(route);
    auto *save = button("save", "保存配置和密钥");
    save->setEnabled(!preferences.isEmpty());
    auto *forget = button("forget", "忘记密钥");
    forget->setToolTip("从当前 Windows 用户的凭据管理器中删除此接口的密钥");
    auto *buttons = new QHBoxLayout;
    buttons->addWidget(save, 1);
    buttons->addWidget(forget);
    layout->addLayout(buttons);
    auto *notice = label({});
    notice->setObjectName("ai.keyStatus");
    layout->addWidget(notice);
    // 查询当前接口的本地凭据状态，刷新提示和忘记密钥按钮。
    const auto refreshKey = [this, notice, forget]
    {
        const auto state = keys_.read(endpoint_->text());
        forget->setEnabled(state != GatewayKey::State::Missing);
        if (state == GatewayKey::State::Saved)
        {
            key_->setPlaceholderText("已保存 · 留空沿用，输入可替换");
            notice->setText("此接口的密钥已保存在 Windows 凭据管理器。");
        }
        else
        {
            key_->setPlaceholderText("输入 API 密钥");
            notice->setText(state == GatewayKey::State::Unavailable ? "无法读取 Windows 凭据，请检查权限或重新输入。"
                                                                    : "保存后，密钥由当前用户的 Windows 凭据管理器保管。");
        }
    };
    if (!preferences.isEmpty())
    {
        QSettings settings(preferences, QSettings::IniFormat);
        settings.setIniCodec("UTF-8");
        endpoint_->setText(settings.value("assistant/endpoint").toString());
        model_->setText(settings.value("assistant/model").toString());
    }
    refreshKey();
    connect(forget, &QPushButton::clicked, this,
            // 用户确认后删除当前接口在本机保存的凭据，并重置与该凭据关联的界面状态。
            [this, notice, refreshKey]
            {
                const auto endpoint = endpoint_->text().trimmed();
                if (QMessageBox::question(this, "忘记密钥", "删除本机保存的当前接口密钥？地址和模型名会保留。", QMessageBox::Yes | QMessageBox::No,
                                          QMessageBox::No) != QMessageBox::Yes)
                    return;
                if (!keys_.forget(endpoint))
                {
                    notice->setText("无法删除密钥，请检查 Windows 凭据管理器权限。");
                    return;
                }
                cancel();
                flow_.resetConversation();
                consent_->setChecked(false);
                key_->clear();
                refreshKey();
                notice->setText("已忘记此接口的密钥，地址和模型名保留。");
            });
    connect(save, &QPushButton::clicked, this,
            // 先验证接口和模型名，再保存助手设置及用户输入的凭据。
            [this, preferences, notice, refreshKey]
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
                if (settings.status() != QSettings::NoError)
                {
                    notice->setText("配置写入失败，未修改已保存的密钥。");
                    return;
                }
                // 空密钥表示沿用，只有明确选择“忘记密钥”才会删除已有凭据。
                if (!key_->text().trimmed().isEmpty())
                {
                    const auto error = keys_.save(endpoint_->text(), key_->text().trimmed().toUtf8());
                    if (!error.isEmpty())
                    {
                        notice->setText("地址和模型名已保存，密钥未更新。" + error);
                        return;
                    }
                    key_->clear();
                }
                refreshKey();
                notice->setText("已保存配置。" + notice->text());
            });
    layout->addWidget(label("本地短句不联网。其余请求发送本次输入、最近 6 轮联网问答和对象统计，孔位检查最多请求两次。"
                            "仅对话不带图纸统计。不会自动上传工程文件、图层名、坐标、句柄或规则原文。请勿输入敏感内容。"));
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
    // 按当前接口地址推断请求协议，并显示实际请求路径。
    const auto showRoute = [this, route]
    {
        const auto url = assistant::resolveEndpoint(endpoint_->text());
        const auto protocol = assistant::apiForEndpoint(url) == assistant::Api::Responses ? "Responses" : "Chat Completions";
        route->setText(url.isValid() ? QString("%1  ·  POST %2").arg(protocol, url.path()) : "请填写有效的 HTTPS 地址。");
    };
    showRoute();
    connect(endpoint_, &QLineEdit::textChanged, this,
            // 接口地址变化时清空输入的密钥和发送授权，并重新计算请求路径。
            [this, showRoute, refreshKey]
            {
                key_->clear();
                consent_->setChecked(false);
                testResult_->clear();
                showRoute();
                refreshKey();
            });
    connect(model_, &QLineEdit::textChanged, this,
            // 模型配置变化时清除当前发送授权和上次连接测试结果。
            [this]
            {
                consent_->setChecked(false);
                testResult_->clear();
            });
    connect(key_, &QLineEdit::textChanged, testResult_, &QLabel::clear);
    connect(consent_, &QCheckBox::toggled, this,
            // 发送授权变化时取消当前流程，重置与原授权关联的对话和测试状态。
            [this]
            {
                cancel();
                flow_.resetConversation();
                testResult_->clear();
            });
    layout->addStretch();
    return config;
}
} // namespace agentcad
