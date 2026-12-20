#include "workspace/workspace.h"
#include <DockManager.h>
#include <DockWidget.h>
#include <FloatingDockContainer.h>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSslSocket>
#include <QTabWidget>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <gtest/gtest.h>
#include <pythonoda/assistant/agent_protocol.h>
#include <pythonoda/assistant/knowledge.h>

namespace pythonoda
{
class CadAssistant : public ::testing::Test
{
protected:
    inline static std::unique_ptr<oda::Runtime> runtime;

    static void SetUpTestSuite()
    {
        runtime = std::make_unique<oda::Runtime>();
    }

    static void TearDownTestSuite()
    {
        runtime.reset();
    }

    QTemporaryDir dir;
    Workspace window{*runtime};
    Canvas *page = nullptr;
    QWidget *panel = nullptr;
    QPlainTextEdit *output = nullptr;
    QComboBox *intent = nullptr;
    QPushButton *confirm = nullptr;
    const QString root = QString::fromWCharArray(PYTHONODA_TEST_SCRIPT_ROOT);

    QPushButton *button(const QString &name)
    {
        return panel->findChild<QPushButton *>("ai." + name);
    }

    QLineEdit *field(const QString &name)
    {
        return panel->findChild<QLineEdit *>("ai." + name);
    }

    void run(const QString &text)
    {
        window.scripts.console(*page, text, true);
    }

    void sample()
    {
        window.scripts.execute(*page, "script", root + "/examples/assistant_holes.py");
    }

    void preview()
    {
        intent->setCurrentIndex(3);
        button("local")->click();
    }

    void SetUp() override
    {
        ASSERT_TRUE(dir.isValid());
        window.setAttribute(Qt::WA_DontShowOnScreen);
        auto *docks = qobject_cast<ads::CDockManager *>(window.centralWidget());
        QObject::connect(docks, &ads::CDockManager::floatingWidgetCreated,
                         [](ads::CFloatingDockContainer *frame) { frame->setAttribute(Qt::WA_DontShowOnScreen); });
        window.loadPreferences(dir.filePath("prefs.ini"));
        window.addDrawing();
        window.resize(1550, 950);
        window.show();
        page = window.current();
        auto *action = window.findChild<QAction *>("action.assistant");
        ASSERT_TRUE(action);
        action->trigger();
        QApplication::processEvents();
        auto *dock = docks->findDockWidget("cad.assistant");
        ASSERT_TRUE(dock && dock->isFloating());
        panel = dock->widget();
        output = panel->findChild<QPlainTextEdit *>("ai.output");
        intent = panel->findChild<QComboBox *>("ai.intent");
        confirm = button("confirm");
        ASSERT_TRUE(output && intent && confirm && !confirm->isEnabled());
    }
};

TEST_F(CadAssistant, ConfirmChangesOnlyBadHolesAndRefreshesExistingCellsInOneUndo)
{
    sample();
    auto &s = page->session;
    auto before = s.model();
    const auto revision = s.revision();
    button("local")->click();
    ASSERT_TRUE(output->toPlainText().contains("孔径异常 1，位置异常 1")) << output->toPlainText().toStdString();
    EXPECT_FALSE(confirm->isEnabled());
    preview();
    ASSERT_TRUE(confirm->isEnabled()) << output->toPlainText().toStdString();
    EXPECT_EQ(revision, s.revision());
    button("cancel")->click();
    EXPECT_FALSE(confirm->isEnabled());
    EXPECT_EQ(firstDifference(before, s.model()), "");
    preview();
    QApplication::processEvents();
    EXPECT_TRUE(panel->window()->grab().save("assistant-preview.png"));
    EXPECT_TRUE(page->grab().save("assistant-before.png"));
    confirm->click();
    ASSERT_TRUE(output->toPlainText().contains("已修改 2 个孔")) << output->toPlainText().toStdString();
    ASSERT_FALSE(confirm->isEnabled());
    const auto corrected = s.model();
    EXPECT_EQ(before.entities.size(), corrected.entities.size());
    run(R"PY(
from math import hypot
items = cad.context.active_document.model_space
holes = [e for e in items if e.layer == "螺栓孔"]
assert len(holes)==8 and all(abs(e.radius-7)<1e-8 and abs(hypot(*e.center)-60)<1e-8 for e in holes)
assert sorted(e.radius for e in items if e.layer == "法兰轮廓") == [32,80]
assert [e.text for e in items if e.type=="TEXT"].count("14.000")==8
)PY");
    preview();
    EXPECT_FALSE(confirm->isEnabled());
    EXPECT_TRUE(output->toPlainText().contains("没有需要写入"));
    QTemporaryDir out(QDir::currentPath() + "/assistant-XXXXXX");
    ASSERT_TRUE(out.isValid());
    const auto file = out.filePath("复核后.dwg").toStdWString();
    s.saveCopy(file);
    EXPECT_EQ(firstDifference(corrected, oda::Drawing::open(*runtime, file)->snapshot()), "");
    out.setAutoRemove(false);
    EXPECT_TRUE(page->grab().save("assistant-after.png"));
    page->execute("UNDO");
    EXPECT_EQ(firstDifference(before, s.model()), "");
    page->execute("REDO");
    EXPECT_EQ(firstDifference(corrected, s.model()), "");
}

TEST_F(CadAssistant, TableOnlyUsesMeasuredHolesAndRepairOnlyLeavesTheTableUntouched)
{
    sample();
    auto &session = page->session;
    run("next(e for e in cad.context.active_document.model_space if e.layer=='螺栓孔' and e.radius==6).radius=5");
    const auto before = session.model();
    intent->setCurrentIndex(2);
    button("local")->click();
    ASSERT_TRUE(confirm->isEnabled()) << output->toPlainText().toStdString();
    EXPECT_TRUE(output->toPlainText().contains("不修改孔"));
    EXPECT_TRUE(output->toPlainText().contains("12.000 → 10.000"));
    EXPECT_FALSE(output->toPlainText().contains("拟修正"));
    auto *tabs = panel->findChild<QTabWidget *>("ai.tabs");
    tabs->setCurrentIndex(1);
    EXPECT_FALSE(confirm->isEnabled());
    tabs->setCurrentIndex(0);
    ASSERT_TRUE(confirm->isEnabled());
    confirm->click();
    ASSERT_TRUE(output->toPlainText().contains("已修改 0 个孔"));
    run(R"PY(
items = cad.context.active_document.model_space
assert any(e.layer=="螺栓孔" and e.radius==5 for e in items)
assert any(e.type=="TEXT" and e.text=="10.000" for e in items)
)PY");
    page->execute("UNDO");
    EXPECT_EQ(firstDifference(before, session.model()), "");
    intent->setCurrentIndex(1);
    button("local")->click();
    ASSERT_TRUE(confirm->isEnabled());
    EXPECT_TRUE(output->toPlainText().contains("已有孔位表不会同步更新"));
    confirm->click();
    run(R"PY(
items = cad.context.active_document.model_space
assert all(e.radius==7 for e in items if e.layer=="螺栓孔")
assert any(e.type=="TEXT" and e.text=="12.000" for e in items)
)PY");
    page->execute("UNDO");
    EXPECT_EQ(firstDifference(before, session.model()), "");
}

TEST_F(CadAssistant, InvalidatesStalePlansAndRejectsUnknownTablesAndLockedLayers)
{
    sample();
    auto &s = page->session;
    const auto original = s.model();
    preview();
    ASSERT_TRUE(confirm->isEnabled());
    s.select({original.entities.begin()->first}, false, false);
    confirm->click();
    EXPECT_EQ(firstDifference(original, s.model()), "");
    EXPECT_FALSE(confirm->isEnabled());
    preview();
    run("doc = cad.context.active_document\ncad.draw.line((0,0),(1,1),layer='孔位表')");
    EXPECT_FALSE(confirm->isEnabled());
    const auto damaged = s.model();
    preview();
    EXPECT_FALSE(confirm->isEnabled());
    EXPECT_TRUE(output->toPlainText().contains("人工核对旧表"));
    EXPECT_EQ(firstDifference(damaged, s.model()), "");
    page->execute("UNDO");
    run("doc.layers.get('螺栓孔').locked=True");
    preview();
    EXPECT_FALSE(confirm->isEnabled());
    EXPECT_TRUE(output->toPlainText().contains("锁定"));
    page->execute("UNDO");
    run("next(e for e in doc.model_space if e.layer=='螺栓孔').center=(0,0)");
    preview();
    EXPECT_FALSE(confirm->isEnabled());
    EXPECT_TRUE(output->toPlainText().contains("人工匹配"));
    page->execute("UNDO");
    preview();
    EXPECT_TRUE(confirm->isEnabled());
    window.addDrawing();
    EXPECT_FALSE(confirm->isEnabled());
    EXPECT_EQ(firstDifference(original, s.model()), "");
    EXPECT_FALSE(window.current()->session.modified());
}

TEST_F(CadAssistant, GeneratesANewTableAndRollsBackIfTheTableFailsAfterRepair)
{
    window.scripts.manage("load", root + "/plugins/flange/plugin.json");
    window.scripts.execute(*page, "command", "FLANGE");
    run("next(e for e in cad.context.active_document.model_space if e.layer=='螺栓孔').radius=5");
    const auto before = page->session.model();
    auto rule = assistant::readKnowledge(QApplication::applicationDirPath() + "/knowledge/hole_rules.json").first().rule;
    // 故意让表的两列因浮点精度重合。前面的修孔必须随着绘表失败一并回滚。
    rule["tx"] = 1e19;
    QJsonObject args{{"rule", rule}, {"intent", "repair_table"}};
    auto data = [&] { return QString::fromUtf8(QJsonDocument(args).toJson(QJsonDocument::Compact)); };
    auto plan = QJsonDocument::fromJson(window.scripts.execute(*page, "assistant_plan", data()).toUtf8()).object();
    ASSERT_FALSE(plan.value("stamp").toString().isEmpty());
    args["stamp"] = "replaced";
    EXPECT_THROW(window.scripts.execute(*page, "assistant_apply", data()), std::runtime_error);
    args["stamp"] = plan["stamp"];
    EXPECT_THROW(window.scripts.execute(*page, "assistant_apply", data()), std::runtime_error);
    EXPECT_EQ(firstDifference(before, page->session.model()), "");
    preview();
    ASSERT_TRUE(confirm->isEnabled());
    confirm->click();
    EXPECT_TRUE(output->toPlainText().contains("已复核 8 行")) << output->toPlainText().toStdString();
    page->execute("UNDO");
    EXPECT_EQ(firstDifference(before, page->session.model()), "");
}

TEST_F(CadAssistant, KnowledgeMatchesRulesAndFailsClosedOnInvalidEntries)
{
    auto entries = assistant::readKnowledge(QApplication::applicationDirPath() + "/knowledge/hole_rules.json");
    EXPECT_EQ(entries.size(), 3);
    EXPECT_EQ(assistant::retrieve(entries, "检查法兰孔位"), 0);
    EXPECT_EQ(assistant::retrieve(entries, "PLATE4 安装孔"), 1);
    EXPECT_EQ(assistant::retrieve(entries, "用EX-PLATE4核对法兰孔位"), 1);
    EXPECT_EQ(assistant::retrieve(entries, "用ex-plate检查"), 2);
    EXPECT_EQ(assistant::retrieve(entries, "EX-PLATE 和 EX-PLATE4"), -1);
    EXPECT_EQ(assistant::retrieve(entries, "没有相关条目"), -1);
    entries.append(entries.first());
    EXPECT_EQ(assistant::retrieve(entries, "检查法兰孔位"), -1);
    QFile bad(dir.filePath("bad.json"));
    ASSERT_TRUE(bad.open(QIODevice::WriteOnly));
    bad.write(R"({"schema":1,"entries":[{"id":"bad","rule":{"python":"untrusted"}}]})");
    bad.close();
    EXPECT_THROW(assistant::readKnowledge(bad.fileName()), std::invalid_argument);
}

// 使用真实 Qt HTTP 链路和一次性的回环监听端口，测试中不读取环境密钥、不访问外部模型。
class TestGateway final : public QTcpServer
{
public:
    QList<QByteArray> bodies;
    QList<QByteArray> headers;
    QStringList actions;

    TestGateway()
    {
        connect(this, &QTcpServer::newConnection, this,
                [this]
                {
                    auto *peer = nextPendingConnection();
                    connect(peer, &QTcpSocket::readyRead, peer,
                            [this, peer, buffer = QByteArray{}]() mutable
                            {
                                buffer += peer->readAll();
                                const int end = buffer.indexOf("\r\n\r\n");
                                if (end < 0)
                                    return;
                                auto head = buffer.left(end);
                                int length = -1;
                                for (const auto &line : head.toLower().split('\n'))
                                    if (line.startsWith("content-length:"))
                                        length = line.mid(15).trimmed().toInt();
                                if (length < 0 || buffer.size() < end + 4 + length)
                                    return;
                                headers.append(head);
                                bodies.append(buffer.mid(end + 4, length));
                                if (actions.isEmpty())
                                    return;
                                const auto action = actions.takeFirst();
                                const QJsonObject instruction{{"action", action}, {"message", "请按知识库核查孔位。"}};
                                const QJsonObject message{{"content", QString::fromUtf8(QJsonDocument(instruction).toJson(QJsonDocument::Compact))}};
                                const QJsonObject choice{{"message", message}, {"finish_reason", "stop"}};
                                const auto body = QJsonDocument(QJsonObject{{"choices", QJsonArray{choice}}}).toJson(QJsonDocument::Compact);
                                peer->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: " +
                                            QByteArray::number(body.size()) + "\r\n\r\n" + body);
                                peer->disconnectFromHost();
                            });
                });
    }
};

TEST_F(CadAssistant, GatewayReceivesOnlyStatisticsAndCannotPerformWrites)
{
    EXPECT_TRUE(QSslSocket::supportsSsl());
    TestGateway gateway;
    ASSERT_TRUE(gateway.listen(QHostAddress::LocalHost, 0));
    gateway.actions << "check_holes" << "repair_table" << "unknown_tool" << "answer";
    auto *task = panel->findChild<QPlainTextEdit *>("ai.task");
    auto *consent = panel->findChild<QCheckBox *>("ai.consent");
    auto *tabs = panel->findChild<QTabWidget *>("ai.tabs");
    ASSERT_TRUE(task && consent && tabs);
    sample();
    run("cad.draw.text((50,42),'私有项目代号')");
    const auto before = page->session.model();
    task->setPlainText("检查当前图的孔位，修正异常并重新生成孔位表");
    button("retrieve")->click();
    button("send")->click();
    EXPECT_EQ(tabs->currentIndex(), 1);
    EXPECT_TRUE(gateway.bodies.isEmpty());
    field("endpoint")->setText(QString("http://127.0.0.1:%1/v1/chat/completions").arg(gateway.serverPort()));
    field("model")->setText("local-model");
    field("key")->setText("synthetic-test-key");
    EXPECT_EQ(field("key")->echoMode(), QLineEdit::Password);
    consent->setChecked(true);
    button("save")->click();
    QFile ini(dir.filePath("prefs.ini"));
    ASSERT_TRUE(ini.open(QIODevice::ReadOnly));
    auto config = ini.readAll();
    EXPECT_TRUE(config.contains("local-model"));
    EXPECT_FALSE(config.contains("synthetic-test-key"));
    ini.close();
    QApplication::processEvents();
    field("key")->clear();
    EXPECT_TRUE(panel->window()->grab().save("assistant-model.png"));
    field("key")->setText("synthetic-test-key");
    button("back")->click();
    button("send")->click();
    ASSERT_TRUE(QTest::qWaitFor([&] { return confirm->isEnabled(); }, 6000)) << output->toPlainText().toStdString();
    ASSERT_EQ(gateway.bodies.size(), 2);
    for (int i = 0; i < gateway.bodies.size(); ++i)
    {
        EXPECT_TRUE(gateway.headers[i].startsWith("POST /v1/chat/completions HTTP/1.1"));
        EXPECT_TRUE(gateway.headers[i].contains("Bearer synthetic-test-key"));
        const auto &body = gateway.bodies[i];
        EXPECT_FALSE(body.contains("私有项目代号") || body.contains("螺栓孔") || body.contains("EX-FLANGE") || body.contains("synthetic-test-key"));
        EXPECT_FALSE(body.contains("24.461") || body.contains("未命名") || body.contains("assistant_holes"));
        auto request = QJsonDocument::fromJson(body).object();
        EXPECT_EQ(request.value("model").toString(), "local-model");
        const auto input = request["messages"].toArray().last().toObject()["content"].toString();
        const auto facts = QJsonDocument::fromJson(input.toUtf8()).object()["observation"].toObject();
        if (i == 0)
            EXPECT_EQ(facts["types"].toObject()["CIRCLE"].toInt(), 10);
        else
            EXPECT_EQ(facts["changes"].toInt(), 2);
    }
    EXPECT_EQ(firstDifference(before, page->session.model()), "");
    confirm->click();
    EXPECT_TRUE(output->toPlainText().contains("已修改 2 个孔")) << output->toPlainText().toStdString();
    page->execute("UNDO");
    EXPECT_EQ(firstDifference(before, page->session.model()), "");
    button("send")->click();
    ASSERT_TRUE(QTest::qWaitFor([&] { return button("send")->isEnabled(); }, 5000));
    EXPECT_FALSE(confirm->isEnabled());
    EXPECT_TRUE(output->toPlainText().contains("未开放的动作"));
    task->setPlainText("当前图里有多少个实体");
    button("send")->click();
    ASSERT_TRUE(QTest::qWaitFor([&] { return button("send")->isEnabled(); }, 5000));
    EXPECT_TRUE(output->toPlainText().contains("本次只读"));
    EXPECT_FALSE(confirm->isEnabled());
    button("send")->click();
    ASSERT_TRUE(QTest::qWaitFor([&] { return gateway.bodies.size() == 5; }, 5000));
    button("cancel")->click();
    EXPECT_TRUE(button("send")->isEnabled());
    EXPECT_FALSE(confirm->isEnabled());
    field("endpoint")->setText("http://example.invalid/v1/chat/completions");
    button("save")->click();
    ASSERT_TRUE(ini.open(QIODevice::ReadOnly));
    EXPECT_FALSE(ini.readAll().contains("example.invalid"));
    ini.close();
    EXPECT_TRUE(field("key")->text().isEmpty());
    EXPECT_FALSE(consent->isChecked());
    consent->setChecked(true);
    button("send")->click();
    EXPECT_TRUE(output->toPlainText().contains("HTTPS"));
    EXPECT_EQ(firstDifference(before, page->session.model()), "");
}

TEST_F(CadAssistant, ProtocolRejectsProposalsBeforeTheLocalCheckAndUnexpectedArguments)
{
    using namespace assistant;
    const auto response = [](const QString &json)
    {
        const QJsonObject item{{"finish_reason", "stop"}, {"message", QJsonObject{{"content", json}}}};
        return QJsonDocument(QJsonObject{{"choices", QJsonArray{item}}}).toJson();
    };
    EXPECT_THROW(parse(Stage::Inspect, response(R"({"action":"repair","message":"x"})")), std::runtime_error);
    EXPECT_THROW(parse(Stage::Review, response(R"({"action":"repair","message":"x","args":"extra"})")), std::runtime_error);
    EXPECT_THROW(parse(Stage::Review, response(R"({"action":"check_holes","message":"x"})")), std::runtime_error);
    EXPECT_THROW(parse(Stage::Inspect, QByteArray("invalid")), std::runtime_error);
    EXPECT_EQ(parse(Stage::Review, response(R"({"action":"table","message":"x"})")).action, "table");
}
} // namespace pythonoda
