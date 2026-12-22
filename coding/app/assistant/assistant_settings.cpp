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
#include <QSpinBox>
#include <QTabWidget>
#include <QUuid>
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

    box->addWidget(label("模型可读取选定规则的尺寸要求。检查和修改均使用当前范围，模型不能切换规范。"));
    box->addStretch();
    connect(query, &QLineEdit::returnPressed, search, &QPushButton::click);
    for (auto *combo : {source_, scope_})
        connect(combo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
                // 放弃当前助手任务，刷新所选图元说明。
                [this]
                {
                    cancel();
                    flow_.resetConversation();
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
            // 仅用设置页的查询框检索规则，并提示找不到唯一结果的情况。
            [this, query]
            {
                cancel();
                const int index = assistant::retrieve(entries_, query->text());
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

void AssistantPanel::stopTest()
{
    if (!testing_)
        return;
    probe_.cancel();
    testing_ = false;
    test_->setText("测试连接");
    testTools_->setEnabled(true);
    testResult_->setText("已取消测试。");
}

void AssistantPanel::testConnection(bool checkTools)
{
    if (testing_)
        return stopTest();
    if (!consent_->isChecked())
    {
        testResult_->setText("请先勾选发送授权。测试只使用合成数据。");
        return;
    }

    using namespace assistant;
    testing_ = true;
    test_->setText("取消测试");
    testTools_->setEnabled(false);
    testResult_->setText("正在等待网关回复…");
    // 探针只有一个不访问文档的虚拟工具。随机校验码仅通过工具结果传递，可发现只支持聊天的代理。
    const auto nonce = QUuid::createUuid().toString(QUuid::Id128).left(12);
    probe_.event = [this, checkTools, nonce](const AgentEvent &event)
    {
        using Kind = AgentEvent::Kind;
        if (event.kind != Kind::Completed && event.kind != Kind::Failed)
            return;
        testing_ = false;
        test_->setText("测试连接");
        testTools_->setEnabled(true);
        if (event.kind == Kind::Failed)
            testResult_->setText(event.text);
        else if (checkTools)
            testResult_->setText(event.text.contains(nonce) ? "工具测试成功 · 已验证函数调用和结果回传。"
                                                            : "未验证工具回传，请检查模型和网关的函数调用支持。");
        else
            testResult_->setText("连接成功 · " + event.text.simplified().left(80));
    };
    try
    {
        ToolRegistry registry;
        QString prompt = "你好，请用一句简短的中文回应。";
        if (checkTools)
        {
            prompt = "请调用一次 cad_probe，收到工具返回值后只回答其中的 code 字段。";
            registry.add(
                {"cad_probe", "返回本次测试的校验码。", {{"type", "object"}, {"properties", QJsonObject{}}, {"additionalProperties", false}}});
        }
        probe_.start(
            connection(), "请遵循用户要求进行连通性测试。", {QJsonObject{{"role", "user"}, {"content", prompt}}}, registry,
            [nonce](const QString &, const QJsonObject &args)
            {
                if (!args.isEmpty())
                    throw std::runtime_error("测试工具不接受任何参数。");
                return ToolExecution{{{"ok", true}, {"code", nonce}}, {}};
            },
            checkTools ? 2 : 1);
    }
    catch (const std::exception &e)
    {
        stopTest();
        testResult_->setText(QString::fromUtf8(e.what()));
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
    allowMutations_ = new QCheckBox("允许 Agent 提出图纸修改方案");
    allowMutations_->setObjectName("ai.allowMutations");
    allowMutations_->setChecked(true);
    allowMutations_->setToolTip("关闭后仍可读图和回答问题，模型不能生成修改方案。");
    layout->addWidget(allowMutations_);
    shareDetails_ = new QCheckBox("本次允许发送查询到的坐标和图层名");
    shareDetails_->setObjectName("ai.shareDetails");
    layout->addWidget(shareDetails_);
    showTools_ = new QCheckBox("显示工具调用过程");
    showTools_->setObjectName("ai.showTools");
    showTools_->setChecked(true);
    layout->addWidget(showTools_);
    auto *agentOptions = new QFormLayout;
    maxTurns_ = new QSpinBox;
    maxTurns_->setObjectName("ai.maxTurns");
    maxTurns_->setRange(1, 16);
    maxTurns_->setValue(8);
    maxTurns_->setToolTip("限制单次任务的模型循环次数，防止异常工具调用持续运行。");
    agentOptions->addRow("最大 Agent 轮数", maxTurns_);
    layout->addLayout(agentOptions);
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
        maxTurns_->setValue(settings.value("assistant/max_turns", 8).toInt());
        allowMutations_->setChecked(settings.value("assistant/allow_mutations", true).toBool());
        showTools_->setChecked(settings.value("assistant/show_tools", true).toBool());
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
                settings.setValue("assistant/max_turns", maxTurns_->value());
                settings.setValue("assistant/allow_mutations", allowMutations_->isChecked());
                settings.setValue("assistant/show_tools", showTools_->isChecked());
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
    layout->addWidget(label("每条消息都发给模型，可携带最近 6 轮问答。读图模式按需发送统计、测量结果和规则数值。"
                            "坐标和图层名须额外授权。不会自动发送文件、实体句柄或预览快照。请勿输入敏感内容。"
                            "每轮请求可能计费，改图需逐次确认。"));
    consent_ = new QCheckBox("允许向当前网关发送上述内容");
    consent_->setObjectName("ai.consent");
    layout->addWidget(consent_);
    test_ = button("test", "测试连接");
    testTools_ = button("testTools", "测试工具调用");
    auto *probes = new QHBoxLayout;
    probes->addWidget(test_);
    probes->addWidget(testTools_);
    layout->addLayout(probes);
    auto *hint = label("连接测试发送一次问候。工具测试最多请求两次，用随机校验码验证回传，不读取图纸。");
    layout->addWidget(hint);
    testResult_ = label({});
    testResult_->setObjectName("ai.testResult");
    layout->addWidget(testResult_);
    connect(test_, &QPushButton::clicked, this, [this] { testConnection(false); });
    connect(testTools_, &QPushButton::clicked, this, [this] { testConnection(true); });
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
                shareDetails_->setChecked(false);
                testResult_->clear();
                showRoute();
                refreshKey();
            });
    connect(model_, &QLineEdit::textChanged, this,
            // 模型配置变化时清除当前发送授权和上次连接测试结果。
            [this]
            {
                consent_->setChecked(false);
                shareDetails_->setChecked(false);
                testResult_->clear();
            });
    connect(key_, &QLineEdit::textChanged, testResult_, &QLabel::clear);
    for (auto *option : {allowMutations_, shareDetails_})
        connect(option, &QCheckBox::toggled, this,
                [this]
                {
                    cancel();
                    flow_.resetConversation();
                });
    connect(chatOnly_, &QCheckBox::toggled, this, [this] { shareDetails_->setChecked(false); });
    connect(maxTurns_, QOverload<int>::of(&QSpinBox::valueChanged), this, [this] { cancel(); });
    connect(consent_, &QCheckBox::toggled, this,
            // 发送授权变化时取消当前流程，重置与原授权关联的对话和测试状态。
            [this]
            {
                cancel();
                flow_.resetConversation();
                if (!consent_->isChecked())
                    shareDetails_->setChecked(false);
                testResult_->clear();
            });
    layout->addStretch();
    return config;
}
} // namespace agentcad
