#include "assistant/assistant_panel.h"
#include "workspace/profile.h"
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
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QSslSocket>
#include <QTabWidget>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QTextEdit>
#include <QTimer>
#include <agentcad/assistant/agent_protocol.h>
#include <agentcad/assistant/chat_client.h>
#include <agentcad/assistant/knowledge.h>
#include <gtest/gtest.h>

namespace agentcad
{
namespace
{
/// 构造兼容 OpenAI Chat 的测试回复。
/// @param json 助手消息正文。
/// @param reason 回复结束原因。
QByteArray modelReply(const QString &json, const QString &reason = "stop")
{
    const QJsonObject item{{"finish_reason", reason}, {"message", QJsonObject{{"content", json}}}};
    return QJsonDocument(QJsonObject{{"choices", QJsonArray{item}}}).toJson();
}
} // namespace

// 使用真实 Qt HTTP 链路和一次性的回环监听端口，测试中不读取环境密钥、不访问外部模型。
class TestGateway final : public QTcpServer
{
public:
    QList<QByteArray> bodies;
    QList<QByteArray> headers;
    QList<QByteArray> replies;
    bool autoFinish = false;

    /// 为本地网关测试接入回环请求处理，收集输入并发送预设回复。
    TestGateway()
    {
        connect(this, &QTcpServer::newConnection, this,
                // 接受测试网关的新连接，并为它配置独立的请求缓冲区。
                [this]
                {
                    auto *peer = nextPendingConnection();
                    connect(peer, &QTcpSocket::readyRead, peer,
                            // 收齐完整请求后记录头部和正文，再按测试顺序回应或暂缓回应。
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
                                const auto request = QJsonDocument::fromJson(buffer.mid(end + 4, length)).object();
                                const bool stream = request.value("stream").toBool();
                                // 根据请求协议发送完整响应并关闭连接。
                                // 参数 body 为非流式响应正文，stream 控制是否包装 Responses SSE 事件。
                                auto respond = [peer, stream](const QByteArray &body)
                                {
                                    QByteArray response = body;
                                    QByteArray contentType = "application/json";
                                    if (stream)
                                    {
                                        const auto completed =
                                            QJsonObject{{"type", "response.completed"}, {"response", QJsonDocument::fromJson(body).object()}};
                                        response =
                                            "event: response.completed\ndata: " + QJsonDocument(completed).toJson(QJsonDocument::Compact) + "\n\n";
                                        contentType = "text/event-stream";
                                    }
                                    peer->write("HTTP/1.1 200 OK\r\nContent-Type: " + contentType + "\r\nConnection: close\r\nContent-Length: " +
                                                QByteArray::number(response.size()) + "\r\n\r\n" + response);
                                    peer->disconnectFromHost();
                                };
                                // 网站首页也可能返回 HTTP 200。旧版把首页 HTML 交给 choices 解析器。
                                if (head.startsWith("POST / HTTP/"))
                                    return respond("<!DOCTYPE html><html>gateway</html>");
                                if (!replies.isEmpty())
                                    return respond(replies.takeFirst());
                                // 只有测试明确设置的默认收尾才自动答复；其他空队列模拟网络等待。
                                if (autoFinish && request["messages"].toArray().last().toObject()["role"] == "tool")
                                {
                                    const auto message = request["messages"].toArray().last().toObject();
                                    const auto data = QJsonDocument::fromJson(message["content"].toString().toUtf8()).object();
                                    respond(modelReply(data.value("code").toString("工具结果已收到。")));
                                }
                            });
                });
    }
};

namespace
{
QJsonObject functionCall(const QString &name, const QJsonObject &args = {}, const QString &id = "call1")
{
    const auto raw = QString::fromUtf8(QJsonDocument(args).toJson(QJsonDocument::Compact));
    const QJsonObject function{{"name", name}, {"arguments", raw}};
    return {{"id", id}, {"type", "function"}, {"function", function}};
}

QByteArray callsReply(const QJsonArray &calls)
{
    const QJsonObject message{{"role", "assistant"}, {"tool_calls", calls}};
    const QJsonObject choice{{"finish_reason", "tool_calls"}, {"message", message}};
    return QJsonDocument(QJsonObject{{"choices", QJsonArray{choice}}}).toJson(QJsonDocument::Compact);
}

QByteArray invokeReply(const QString &name, const QJsonObject &args = {}, const QString &id = "call1")
{
    return callsReply({functionCall(name, args, id)});
}

QJsonObject lastResult(const QByteArray &body)
{
    auto message = QJsonDocument::fromJson(body).object()["messages"].toArray().last().toObject();
    return QJsonDocument::fromJson(message["content"].toString().toUtf8()).object();
}
} // namespace

class CadAssistant : public ::testing::Test
{
protected:
    QTemporaryDir dir;
    Workspace window;
    Canvas *page = nullptr;
    QWidget *panel = nullptr;
    QTextEdit *output = nullptr;
    TestGateway model;
    QPushButton *confirm = nullptr;
    const QString root = QString::fromWCharArray(AGENTCAD_TEST_SCRIPT_ROOT);

    /// 按标识查找助手测试界面的按钮。
    /// @param name 省略 ai. 前缀的对象名。
    QPushButton *button(const QString &name)
    {
        return panel->findChild<QPushButton *>("ai." + name);
    }

    /// 按标识查找助手测试界面的输入框。
    /// @param name 省略 ai. 前缀的对象名。
    QLineEdit *field(const QString &name)
    {
        return panel->findChild<QLineEdit *>("ai." + name);
    }

    /// 通过 Python 控制台在助手用例的图纸中执行准备代码。
    /// @param text 要执行的 Python 代码。
    void run(const QString &text)
    {
        window.scripts.console(*page, text, true);
    }

    /// 运行孔位样例，建立用例所需的图形。
    void sample()
    {
        window.scripts.execute(*page, "script", root + "/examples/assistant_holes.py");
    }

    void connectModel()
    {
        ASSERT_TRUE(model.listen(QHostAddress::LocalHost, 0));
        model.autoFinish = true;
        field("endpoint")->setText(QString("http://127.0.0.1:%1").arg(model.serverPort()));
        field("model")->setText("mock");
        panel->findChild<QCheckBox *>("ai.consent")->setChecked(true);
    }

    bool settled()
    {
        return QTest::qWaitFor([&] { return confirm->isEnabled() || button("send")->isEnabled(); }, 5000);
    }

    bool askModel(const QString &task, const QByteArray &reply)
    {
        if (!model.isListening())
            connectModel();
        model.replies << reply;
        panel->findChild<QPlainTextEdit *>("ai.task")->setPlainText(task);
        button("send")->click();
        EXPECT_TRUE(settled()) << output->toPlainText().toStdString();
        return confirm->isEnabled();
    }

    void approve()
    {
        confirm->click();
        ASSERT_TRUE(settled());
    }

    void preview()
    {
        askModel("修正孔位并制表", invokeReply("plan_repair_table"));
    }

    /// 准备独立工作区、图纸和助手面板供用例使用。
    void SetUp() override
    {
        ASSERT_TRUE(dir.isValid());
        window.setAttribute(Qt::WA_DontShowOnScreen);
        auto *docks = qobject_cast<ads::CDockManager *>(window.centralWidget());
        QObject::connect(docks, &ads::CDockManager::floatingWidgetCreated,
                         // 标记测试停靠面板不显示在屏幕上。
                         // 参数 frame 为测试窗口中的停靠面板容器。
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
        output = panel->findChild<QTextEdit *>("ai.output");
        ASSERT_FALSE(button("local"));
        confirm = button("confirm");
        ASSERT_TRUE(output && confirm && !confirm->isEnabled());
    }
};

/// 验证确认时只修改不合格孔和受影响的表格单元，并形成一次撤销。
TEST_F(CadAssistant, ConfirmChangesOnlyBadHolesAndRefreshesExistingCellsInOneUndo)
{
    sample();
    auto &s = page->session;
    auto before = s.model();
    const auto revision = s.revision();
    askModel("检查孔位", invokeReply("check_holes"));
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
    approve();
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
    const auto file = out.filePath("复核后.agcad").toStdWString();
    s.saveCopy(file);
    EXPECT_EQ(firstDifference(corrected, occt::Document::open(file)->snapshot()), "");
    out.setAutoRemove(false);
    EXPECT_TRUE(page->grab().save("assistant-after.png"));
    page->execute("UNDO");
    EXPECT_EQ(firstDifference(before, s.model()), "");
    page->execute("REDO");
    EXPECT_EQ(firstDifference(corrected, s.model()), "");
}

/// 验证只生成表格时使用实测孔位，只修正孔位时保留表格。
TEST_F(CadAssistant, TableOnlyUsesMeasuredHolesAndRepairOnlyLeavesTheTableUntouched)
{
    sample();
    auto &session = page->session;
    run("next(e for e in cad.context.active_document.model_space if e.layer=='螺栓孔' and e.radius==6).radius=5");
    const auto before = session.model();
    askModel("仅制表", invokeReply("plan_table"));
    ASSERT_TRUE(confirm->isEnabled()) << output->toPlainText().toStdString();
    EXPECT_TRUE(output->toPlainText().contains("不修改孔"));
    EXPECT_TRUE(output->toPlainText().contains("12.000 → 10.000"));
    EXPECT_FALSE(output->toPlainText().contains("拟修正"));
    auto *tabs = panel->findChild<QTabWidget *>("ai.tabs");
    tabs->setCurrentIndex(1);
    EXPECT_FALSE(confirm->isEnabled());
    tabs->setCurrentIndex(0);
    ASSERT_TRUE(confirm->isEnabled());
    approve();
    ASSERT_TRUE(output->toPlainText().contains("已修改 0 个孔"));
    run(R"PY(
items = cad.context.active_document.model_space
assert any(e.layer=="螺栓孔" and e.radius==5 for e in items)
assert any(e.type=="TEXT" and e.text=="10.000" for e in items)
)PY");
    page->execute("UNDO");
    EXPECT_EQ(firstDifference(before, session.model()), "");
    askModel("仅修正孔", invokeReply("plan_repair"));
    ASSERT_TRUE(confirm->isEnabled());
    EXPECT_TRUE(output->toPlainText().contains("已有孔位表不会同步更新"));
    approve();
    run(R"PY(
items = cad.context.active_document.model_space
assert all(e.radius==7 for e in items if e.layer=="螺栓孔")
assert any(e.type=="TEXT" and e.text=="12.000" for e in items)
)PY");
    page->execute("UNDO");
    EXPECT_EQ(firstDifference(before, session.model()), "");
}

/// 验证失效方案、未知孔位表和锁定图层无法提交。
TEST_F(CadAssistant, InvalidatesStalePlansAndRejectsUnknownTablesAndLockedLayers)
{
    sample();
    auto &s = page->session;
    const auto original = s.model();
    preview();
    ASSERT_TRUE(confirm->isEnabled());
    s.select({original.entities.begin()->first}, false, false);
    approve();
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

/// 验证可生成新表，且修复后建表失败会回滚整次操作。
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
    // 把测试参数对象序列化成紧凑的 JSON 请求文本。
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
    approve();
    EXPECT_TRUE(output->toPlainText().contains("已复核 8 行")) << output->toPlainText().toStdString();
    page->execute("UNDO");
    EXPECT_EQ(firstDifference(before, page->session.model()), "");
}

/// 验证绘圆方案校验图层和参数，并能回滚复核失败。
TEST_F(CadAssistant, CirclePlanChecksLayerStateParametersAndRollsBackFailedVerification)
{
    auto &session = page->session;
    const auto empty = session.model();
    QJsonObject args{{"x", 1}, {"y", -2}, {"radius", 3.5}, {"layer", "Parts"}};
    QJsonObject request{{"intent", "draw_circle"}};
    // 把当前参数交给脚本控制器的指定动作，并解析返回对象。
    // 参数 action 为脚本控制器动作名。
    auto invoke = [&](const char *action)
    {
        request["args"] = args;
        return QJsonDocument::fromJson(window.scripts.execute(*page, action, QString::fromUtf8(QJsonDocument(request).toJson())).toUtf8()).object();
    };
    for (const auto &name : {"bad/name", "other|Parts", "a\nb"})
    {
        args["layer"] = name;
        EXPECT_THROW(invoke("assistant_plan"), std::runtime_error);
    }
    args["layer"] = "Parts";
    for (double r : {0., 1e-11, 1e300})
    {
        args["radius"] = r;
        EXPECT_THROW(invoke("assistant_plan"), std::runtime_error);
    }
    args["radius"] = 3.5;
    const auto plan = invoke("assistant_plan");
    ASSERT_TRUE(plan["detail"].toString().contains("新建图层"));
    EXPECT_THROW(invoke("assistant_apply"), std::runtime_error);
    request["stamp"] = plan["stamp"];
    args["radius"] = 4;
    EXPECT_THROW(invoke("assistant_apply"), std::runtime_error);
    EXPECT_FALSE(session.canUndo());
    // 模拟 SDK 返回了错误尺寸。复核失败后，刚创建的图层和几何都应回滚。
    try
    {
        run(R"PY(
from cad import _assistant
req = dict(intent="draw_circle", args=dict(x=1, y=-2, radius=3.5, layer="Parts"))
req["stamp"] = _assistant.dispatch("assistant_plan", req)["stamp"]
original_draw = cad.draw.circle
try:
    cad.draw.circle = lambda center, radius, layer: original_draw(center, radius+1, layer)
    _assistant.dispatch("assistant_apply", req)
finally:
    del cad.draw.circle
)PY");
        FAIL() << "expected verification failure";
    }
    catch (const std::runtime_error &error)
    {
        EXPECT_TRUE(QByteArray(error.what()).contains("绘圆复核失败")) << error.what();
    }
    EXPECT_EQ(firstDifference(empty, session.model()), "");
    EXPECT_FALSE(session.canUndo());
    args["radius"] = 3.5;
    run("doc = cad.context.active_document\ndoc.layers.ensure('Parts')");
    const auto existing = session.model();
    EXPECT_THROW(invoke("assistant_apply"), std::runtime_error);
    for (const auto *change : {"locked=True", "visible=False"})
    {
        run(QString("doc.layers.get('Parts').%1").arg(change));
        EXPECT_THROW(invoke("assistant_plan"), std::runtime_error);
        page->execute("UNDO");
    }
    args["layer"] = "parts";
    const auto reuse = invoke("assistant_plan");
    ASSERT_TRUE(reuse["detail"].toString().contains("使用已有图层“Parts”"));
    request["stamp"] = reuse["stamp"];
    EXPECT_TRUE(invoke("assistant_apply")["detail"].toString().contains("已在图层"));
    run("assert len(tuple(doc.layers)) == 2 and doc.model_space[0].layer == 'Parts'");
    page->execute("UNDO");
    EXPECT_EQ(firstDifference(existing, session.model()), "");
}

/// 验证知识库匹配规则以及不合规条目的拒绝行为。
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

/// 验证空白图纸可通过网关问候，无需匹配知识库。
TEST_F(CadAssistant, BareGatewayGreetsOnEmptyDrawingAndDoesNotRequireKnowledge)
{
    TestGateway gateway;
    ASSERT_TRUE(gateway.listen(QHostAddress::LocalHost, 0));
    const QByteArray greeting =
        R"({"choices":[{"message":{"role":"assistant","content":"你好，我是制图助手。","tool_calls":null},"finish_reason":"stop"}]})";
    gateway.replies << greeting << greeting;
    const auto base = QString("http://127.0.0.1:%1").arg(gateway.serverPort());
    field("endpoint")->setText(base);
    field("model")->setText("demo");
    auto *task = panel->findChild<QPlainTextEdit *>("ai.task");
    task->setPlainText("你好");
    panel->findChild<QCheckBox *>("ai.consent")->setChecked(true);
    const auto revision = page->session.revision();
    button("send")->click();
    // 等待请求结束并重新启用发送。
    ASSERT_TRUE(QTest::qWaitFor([&] { return button("send")->isEnabled(); }, 5000));
    EXPECT_TRUE(output->toPlainText().contains("你好，我是制图助手。")) << output->toPlainText().toStdString();
    ASSERT_EQ(gateway.bodies.size(), 1);
    EXPECT_TRUE(gateway.headers.first().startsWith("POST /v1/chat/completions HTTP/1.1"));
    EXPECT_FALSE(confirm->isEnabled());
    button("retrieve")->click();
    EXPECT_EQ(panel->findChild<QComboBox *>("ai.knowledge")->currentIndex(), -1);
    field("endpoint")->setText(base + "/v1/");
    EXPECT_TRUE(task->toPlainText().isEmpty());
    button("recall")->click();
    EXPECT_EQ(task->toPlainText(), "你好");
    panel->findChild<QCheckBox *>("ai.consent")->setChecked(true);
    button("send")->click();
    // 等待当前助手流程返回空闲。
    ASSERT_TRUE(QTest::qWaitFor([&] { return button("send")->isEnabled(); }, 5000));
    ASSERT_EQ(gateway.bodies.size(), 2) << output->toPlainText().toStdString();
    EXPECT_TRUE(gateway.headers.last().startsWith("POST /v1/chat/completions HTTP/1.1"));
    EXPECT_TRUE(output->toPlainText().contains("你好，我是制图助手。"));
    EXPECT_FALSE(confirm->isEnabled());
    EXPECT_EQ(revision, page->session.revision());
    QApplication::processEvents();
    EXPECT_TRUE(panel->window()->grab().save("assistant-greeting.png"));
}

namespace
{
// 凭据路径含本次测试的随机临时目录，即使用例提前退出也只清理自己的合成数据。
struct TemporaryGatewayKey
{
    GatewayKey store;
    QString endpoint;

    /// 清理用例在系统凭据库写入的临时密钥。
    ~TemporaryGatewayKey()
    {
        EXPECT_TRUE(store.forget(endpoint));
    }
};
} // namespace

/// 验证复用较早的工作区时仍可找到对应的保存密钥。
TEST(DesktopStartup, KeepsSavedKeyWhenReusingAnEarlierWorkspace)
{
    // 不依赖绘图内核，只用临时工作区中的合成凭据验证升级和目录隔离。
    for (const char *profileName : legacyProfileNames)
    {
        QTemporaryDir dir;
        ASSERT_TRUE(dir.isValid());
        const QDir legacy(dir.filePath(profileName));
        ASSERT_TRUE(legacy.mkpath("."));
        const auto file = legacy.filePath("workspace.ini");
        ASSERT_TRUE(QFile(file).open(QIODevice::WriteOnly));
        const QString url = "https://gateway.invalid/upgrade/v1";
        TemporaryGatewayKey guard{GatewayKey(file), url};
        ASSERT_TRUE(guard.store.save(url, "synthetic-upgrade").isEmpty());
        const auto fresh = dir.filePath(CAD_PRODUCT_NAME);
        const GatewayKey restored(workspaceProfile(fresh).filePath("workspace.ini"));
        QByteArray key;
        EXPECT_EQ(restored.read(url, &key), GatewayKey::State::Saved);
        EXPECT_TRUE(key == "synthetic-upgrade");
        EXPECT_EQ(GatewayKey(QDir(fresh).filePath("workspace.ini")).read(url), GatewayKey::State::Missing);
        EXPECT_TRUE(restored.forget(url));
        EXPECT_EQ(guard.store.read(url), GatewayKey::State::Missing);
    }
}

/// 验证密钥按工作区及解析后的地址隔离，并拒绝无效更新。
TEST_F(CadAssistant, GatewayKeyIsBoundToProfileAndResolvedPathAndRejectsBadUpdates)
{
    const auto path = dir.filePath("prefs.ini");
    const QString url = "https://gateway.invalid/Team/v1";
    TemporaryGatewayKey guard{GatewayKey(path), url};
    auto &store = guard.store;
    EXPECT_EQ(store.read(url), GatewayKey::State::Missing);
    ASSERT_TRUE(store.save(url, "synthetic-original").isEmpty());
    EXPECT_EQ(GatewayKey(dir.filePath("other.ini")).read(url), GatewayKey::State::Missing);
    for (const auto &other : {"https://gateway.invalid/team/v1", "https://gateway.invalid:8443/Team/v1", "https://gateway.invalid/Team/v1/responses",
                              "https://else.invalid/Team/v1"})
        EXPECT_EQ(store.read(other), GatewayKey::State::Missing);
    EXPECT_FALSE(store.save("http://gateway.invalid/Team/v1", "secret").isEmpty());
    EXPECT_FALSE(store.save(url, QByteArray(5000, 'a')).isEmpty());
    EXPECT_FALSE(store.save(url, QByteArray("a\0b", 3)).isEmpty());
    EXPECT_FALSE(store.save(url, "a\r\nb").isEmpty());
    EXPECT_FALSE(store.save(url, {}).isEmpty());
    QByteArray restored;
    EXPECT_EQ(GatewayKey(path).read(url + "/chat/completions", &restored), GatewayKey::State::Saved);
    EXPECT_TRUE(restored == "synthetic-original");
    EXPECT_TRUE(store.forget(url));
    EXPECT_EQ(store.read(url, &restored), GatewayKey::State::Missing);
    EXPECT_TRUE(restored.isEmpty());
}

/// 验证请求可以使用已保存的密钥，界面不回填原文，且支持换钥和删除。
TEST_F(CadAssistant, RestoresSavedKeyForRequestsWithoutRevealingItAndSupportsRotationAndRemoval)
{
    TestGateway gateway;
    ASSERT_TRUE(gateway.listen(QHostAddress::LocalHost, 0));
    const QString address = QString("http://127.0.0.1:%1").arg(gateway.serverPort());
    const auto path = dir.filePath("prefs.ini");
    TemporaryGatewayKey guard{GatewayKey(path), address};
    field("endpoint")->setText(address);
    field("model")->setText("test-model");
    field("key")->setText("synthetic-first");
    button("save")->click();
    ASSERT_TRUE(field("key")->text().isEmpty());
    ASSERT_TRUE(button("forget")->isEnabled());

    // 重新创建面板，只用设置文件和 Windows 凭据恢复。不能复用旧窗口的内存或授权。
    AssistantPanel reopened(window, path);
    reopened.setAttribute(Qt::WA_DontShowOnScreen);
    // 查找并点击重开窗口中指定的助手按钮。
    // 参数 name 为助手按钮对象名的后缀。
    const auto click = [&](const QString &name) { reopened.findChild<QPushButton *>("ai." + name)->click(); };
    auto *entry = reopened.findChild<QLineEdit *>("ai.key");
    auto *endpoint = reopened.findChild<QLineEdit *>("ai.endpoint");
    auto *consent = reopened.findChild<QCheckBox *>("ai.consent");
    auto *result = reopened.findChild<QLabel *>("ai.testResult");
    auto *forget = reopened.findChild<QPushButton *>("ai.forget");
    ASSERT_TRUE(entry && endpoint && consent && result && forget);
    EXPECT_EQ(endpoint->text(), address);
    EXPECT_EQ(reopened.findChild<QLineEdit *>("ai.model")->text(), "test-model");
    EXPECT_TRUE(entry->text().isEmpty() && entry->placeholderText().contains("已保存"));
    EXPECT_FALSE(consent->isChecked());
    click("test");
    EXPECT_TRUE(result->text().contains("授权"));
    EXPECT_TRUE(gateway.bodies.isEmpty());
    // 排入成功响应、授权并发起连接测试，等待收到请求且界面报告成功。
    const auto probe = [&]
    {
        gateway.replies << R"({"output_text":"ok"})";
        consent->setChecked(true);
        const auto count = gateway.headers.size();
        click("test");
        // 等待网关收到本次请求，且界面显示连接成功。
        return QTest::qWaitFor([&] { return gateway.headers.size() == count + 1 && result->text().contains("连接成功"); }, 5000);
    };
    ASSERT_TRUE(probe());
    EXPECT_TRUE(gateway.headers.last().contains("Bearer synthetic-first"));
    entry->setText("synthetic-second");
    click("save");
    ASSERT_TRUE(entry->text().isEmpty());
    click("save");
    ASSERT_TRUE(probe());
    EXPECT_TRUE(gateway.headers.last().contains("Bearer synthetic-second"));

    endpoint->setText(address + "/v1/responses");
    EXPECT_FALSE(forget->isEnabled());
    EXPECT_FALSE(consent->isChecked());
    ASSERT_TRUE(probe());
    EXPECT_FALSE(gateway.headers.last().toLower().contains("authorization:"));
    endpoint->setText(address);
    EXPECT_TRUE(forget->isEnabled());
    // 安排回答凭据删除确认框，再触发忘记密钥操作。
    // 参数 decision 为确认框中要点击的标准按钮。
    const auto remove = [&](QMessageBox::StandardButton decision)
    {
        QTimer::singleShot(0, &reopened,
                           // 在对话框的事件循环内点击预设的确认或取消按钮。
                           [&reopened, decision]
                           {
                               auto *box = reopened.findChild<QMessageBox *>();
                               ASSERT_TRUE(box);
                               box->button(decision)->click();
                           });
        click("forget");
    };
    remove(QMessageBox::No);
    EXPECT_EQ(guard.store.read(address), GatewayKey::State::Saved);
    remove(QMessageBox::Yes);
    EXPECT_EQ(guard.store.read(address), GatewayKey::State::Missing);
    EXPECT_FALSE(forget->isEnabled());
    EXPECT_FALSE(consent->isChecked());
    ASSERT_TRUE(probe());
    EXPECT_FALSE(gateway.headers.last().toLower().contains("authorization:"));
    QFile ini(path);
    ASSERT_TRUE(ini.open(QIODevice::ReadOnly));
    const auto config = ini.readAll();
    EXPECT_TRUE(config.contains("test-model"));
    EXPECT_FALSE(config.contains("synthetic-"));
    EXPECT_FALSE(config.contains("key="));
    for (const auto &body : gateway.bodies)
        EXPECT_FALSE(body.contains("synthetic-"));
}

/// 验证网关只接收允许的统计信息，写图仍由本地确认控制。
TEST_F(CadAssistant, GatewayReceivesOnlyStatisticsAndCannotPerformWrites)
{
    EXPECT_TRUE(QSslSocket::supportsSsl());
    TestGateway gateway;
    ASSERT_TRUE(gateway.listen(QHostAddress::LocalHost, 0));
    gateway.replies << invokeReply("read_drawing") << invokeReply("check_holes", {}, "check") << invokeReply("plan_repair_table", {}, "plan")
                    << modelReply("已复核") << invokeReply("assistant_apply") << modelReply("请使用可用工具。") << modelReply("请按知识库核查孔位。");
    auto *task = panel->findChild<QPlainTextEdit *>("ai.task");
    auto *consent = panel->findChild<QCheckBox *>("ai.consent");
    auto *tabs = panel->findChild<QTabWidget *>("ai.tabs");
    ASSERT_TRUE(task && consent && tabs);
    sample();
    run("cad.draw.text((50,42),'私有项目代号')");
    const auto before = page->session.model();
    task->setPlainText("检查当前图的孔位，修正异常并重新生成孔位表");
    button("send")->click();
    EXPECT_EQ(tabs->currentIndex(), 1);
    EXPECT_TRUE(gateway.bodies.isEmpty());
    field("endpoint")->setText(QString("http://127.0.0.1:%1/v1/chat/completions").arg(gateway.serverPort()));
    TemporaryGatewayKey guard{GatewayKey(dir.filePath("prefs.ini")), field("endpoint")->text()};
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
    EXPECT_TRUE(field("key")->text().isEmpty());
    EXPECT_TRUE(field("key")->placeholderText().contains("已保存"));
    EXPECT_TRUE(panel->window()->grab().save("assistant-model.png"));
    button("settings")->click();
    button("send")->click();
    // 等待助手方案进入可确认状态。
    ASSERT_TRUE(QTest::qWaitFor([&] { return confirm->isEnabled(); }, 6000)) << output->toPlainText().toStdString();
    ASSERT_EQ(gateway.bodies.size(), 3);
    for (int i = 0; i < gateway.bodies.size(); ++i)
    {
        EXPECT_TRUE(gateway.headers[i].startsWith("POST /v1/chat/completions HTTP/1.1"));
        EXPECT_TRUE(gateway.headers[i].contains("Bearer synthetic-test-key"));
        const auto &body = gateway.bodies[i];
        EXPECT_FALSE(body.contains("私有项目代号") || body.contains("螺栓孔") || body.contains("EX-FLANGE") || body.contains("synthetic-test-key"));
        EXPECT_FALSE(body.contains("24.461") || body.contains("未命名") || body.contains("assistant_holes"));
        auto request = QJsonDocument::fromJson(body).object();
        EXPECT_EQ(request.value("model").toString(), "local-model");
        const auto facts = lastResult(body)["data"].toObject();
        if (i == 0)
            EXPECT_EQ(request["messages"].toArray().last().toObject()["role"], "user");
        else if (i == 1)
            EXPECT_EQ(facts["types"].toObject()["CIRCLE"].toInt(), 10);
        else
            EXPECT_EQ(facts["changes"].toInt(), 2);
    }
    EXPECT_EQ(firstDifference(before, page->session.model()), "");
    approve();
    EXPECT_TRUE(output->toPlainText().contains("已修改 2 个孔")) << output->toPlainText().toStdString();
    page->execute("UNDO");
    EXPECT_EQ(firstDifference(before, page->session.model()), "");
    task->setPlainText("尝试未开放的操作");
    button("send")->click();
    // 等待当前请求处理完毕并恢复发送按钮。
    ASSERT_TRUE(QTest::qWaitFor([&] { return button("send")->isEnabled(); }, 5000));
    EXPECT_FALSE(confirm->isEnabled());
    EXPECT_TRUE(output->toPlainText().contains("未开放的工具"));
    task->setPlainText("当前图里有多少个实体");
    button("send")->click();
    // 等待助手再次接收任务。
    ASSERT_TRUE(QTest::qWaitFor([&] { return button("send")->isEnabled(); }, 5000));
    EXPECT_TRUE(output->toPlainText().contains("请按知识库核查孔位。"));
    EXPECT_FALSE(confirm->isEnabled());
    task->setPlainText("等待取消测试");
    button("send")->click();
    // 等待测试网关记录第八次请求。
    ASSERT_TRUE(QTest::qWaitFor([&] { return gateway.bodies.size() == 8; }, 5000));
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
    task->setPlainText("测试非法地址");
    button("send")->click();
    EXPECT_TRUE(output->toPlainText().contains("HTTPS"));
    EXPECT_EQ(firstDifference(before, page->session.model()), "");
}

/// 验证连接测试和仅对话模式均不执行绘图动作或发送图纸明细。
TEST_F(CadAssistant, ConnectionTestAndChatOnlyCannotSubmitActionsOrIncludeDrawingFacts)
{
    TestGateway gateway;
    ASSERT_TRUE(gateway.listen(QHostAddress::LocalHost, 0));
    gateway.replies
        << R"({"status":"completed","output":[{"type":"reasoning","summary":[]},{"type":"message","role":"assistant","content":[{"type":"output_text","text":"你好，连接正常。"}]}]})"
        << R"({"status":"completed","output":[{"type":"message","role":"assistant","content":[{"type":"output_text","text":"{\"action\":\"check_holes\",\"message\":\"only text\"}"}]}]})";
    auto *task = panel->findChild<QPlainTextEdit *>("ai.task");
    auto *result = panel->findChild<QLabel *>("ai.testResult");
    auto *tabs = panel->findChild<QTabWidget *>("ai.tabs");
    auto *route = panel->findChild<QLabel *>("ai.route");
    auto *chat = panel->findChild<QCheckBox *>("ai.chatOnly");
    auto *consent = panel->findChild<QCheckBox *>("ai.consent");
    ASSERT_TRUE(task && tabs && result && route && chat && consent && button("test"));
    sample();
    const auto revision = page->session.revision();
    task->setPlainText("本地任务原文");
    tabs->setCurrentIndex(1);
    field("endpoint")->setText(QString("http://127.0.0.1:%1/v1/responses").arg(gateway.serverPort()));
    field("model")->setText("local-model");
    EXPECT_TRUE(route->text().contains("Responses"));
    button("test")->click();
    EXPECT_TRUE(result->text().contains("授权"));
    EXPECT_TRUE(gateway.bodies.isEmpty());
    consent->setChecked(true);
    button("test")->click();
    // 等待界面显示连接测试成功。
    ASSERT_TRUE(QTest::qWaitFor([&] { return result->text().contains("连接成功"); }, 5000)) << result->text().toStdString();
    EXPECT_TRUE(result->text().contains("你好，连接正常。"));
    EXPECT_EQ(task->toPlainText(), "本地任务原文");
    ASSERT_EQ(gateway.bodies.size(), 1);
    EXPECT_TRUE(gateway.headers.first().startsWith("POST /v1/responses HTTP/1.1"));
    EXPECT_FALSE(gateway.bodies.first().contains("本地任务原文"));
    QApplication::processEvents();
    EXPECT_TRUE(panel->window()->grab().save("assistant-test-connection.png"));
    button("settings")->click();
    chat->setChecked(true);
    EXPECT_FALSE(button("local"));
    button("send")->click();
    // 等待助手处理响应后恢复发送按钮。
    ASSERT_TRUE(QTest::qWaitFor([&] { return button("send")->isEnabled(); }, 5000));
    ASSERT_EQ(gateway.bodies.size(), 2);
    EXPECT_TRUE(output->toPlainText().contains("only text"));
    EXPECT_FALSE(output->toPlainText().contains("读取当前图纸"));
    EXPECT_FALSE(confirm->isEnabled());
    EXPECT_EQ(page->session.revision(), revision);
    for (const auto &body : gateway.bodies)
    {
        const auto json = QJsonDocument::fromJson(body).object();
        EXPECT_TRUE(json["input"].isArray());
        ASSERT_EQ(json["input"].toArray().size(), 1);
        EXPECT_EQ(json["input"].toArray().first().toObject()["role"].toString(), "user");
        EXPECT_TRUE(json["stream"].toBool());
        EXPECT_FALSE(json["store"].toBool(true));
        EXPECT_FALSE(json.contains("tools") || json.contains("messages") || body.contains("observation") || body.contains("CIRCLE") ||
                     body.contains("螺栓孔"));
    }
    tabs->setCurrentIndex(1);
    button("test")->click();
    // 等待测试网关记录第三次请求。
    ASSERT_TRUE(QTest::qWaitFor([&] { return gateway.bodies.size() == 3; }, 5000));
    button("test")->click();
    EXPECT_TRUE(result->text().contains("取消"));
    EXPECT_EQ(page->session.revision(), revision);
}

/// 验证地址只补全 API 根路径，并拒绝不受支持的响应。
TEST_F(CadAssistant, NormalizesOnlyApiRootsAndRejectsUntrustedResponses)
{
    using namespace assistant;
    EXPECT_EQ(resolveEndpoint("https://example.invalid").path(), "/v1/chat/completions");
    EXPECT_EQ(resolveEndpoint("https://example.invalid/a/v1/").path(), "/a/v1/chat/completions");
    EXPECT_EQ(resolveEndpoint("https://example.invalid/custom/gateway").path(), "/custom/gateway");
    EXPECT_EQ(apiForEndpoint(resolveEndpoint("https://example.invalid/v1/responses/")), Api::Responses);
    EXPECT_FALSE(resolveEndpoint("https://example.invalid/?key=missing").isValid());
    EXPECT_FALSE(resolveEndpoint("http://example.invalid").isValid());
    EXPECT_FALSE(resolveEndpoint("https://user:pass@example.invalid").isValid());
    EXPECT_EQ(parseModelTurn(Api::ChatCompletions,
                             R"({"choices":[{"message":{"content":[{"type":"text","text":"你好"}],"tool_calls":[]},"finish_reason":"stop"}]})")
                  .text,
              "你好");
    const QByteArray missingFinish = R"({"choices":[{"message":{"content":"{\"action\":\"check_holes\",\"message\":\"x\"}"}}]})";
    const QByteArray completed =
        R"({"status":"completed","output":[{"type":"message","role":"assistant","content":[{"type":"output_text","text":"{\"action\":\"check_holes\",\"message\":\"x\"}"}]}]})";
    const QByteArray onlyText = R"({"output_text":"{\"action\":\"repair\",\"message\":\"x\"}"})";
    EXPECT_EQ(parseModelTurn(Api::ChatCompletions, missingFinish).calls.size(), 0);
    EXPECT_EQ(parseModelTurn(Api::Responses, completed).calls.size(), 0);
    EXPECT_EQ(parseModelTurn(Api::Responses, onlyText).calls.size(), 0);
    EXPECT_THROW(parseModelTurn(Api::Responses, R"({"status":"incomplete","output_text":"x"})"), std::runtime_error);
    EXPECT_THROW(parseModelTurn(Api::Responses, R"({"status":"completed","output":[{"type":"function_call"}]})"), std::runtime_error);
    EXPECT_THROW(parseModelTurn(Api::ChatCompletions, R"({"choices":[{"message":{"content":"x","tool_calls":[{}]},"finish_reason":"stop"}]})"),
                 std::runtime_error);
    EXPECT_THROW(parseModelTurn(Api::ChatCompletions, R"({"choices":[{"message":{"content":"x"},"finish_reason":"length"}]})"), std::runtime_error);
    // 检查无效响应被拒绝，诊断包含预期内容且不会带回敏感样例。
    // 参数 bytes 为待解析的响应正文，expected 为预期诊断的子串。
    const auto diagnose = [](const QByteArray &bytes, const char *expected)
    {
        try
        {
            parseModelTurn(Api::ChatCompletions, bytes);
            FAIL() << "unexpected success";
        }
        catch (const std::runtime_error &error)
        {
            EXPECT_TRUE(QByteArray(error.what()).contains(expected)) << error.what();
            EXPECT_FALSE(QByteArray(error.what()).contains("sensitive"));
        }
    };
    diagnose("<HTML>sensitive</HTML>", "网页");
    diagnose("  ", "空内容");
    diagnose("data: sensitive", "流式");
    diagnose(R"({"error":{"message":"sensitive"}})", "错误");
    diagnose(R"({"choices":[]})", "choices");
    diagnose(R"({"unknown":"sensitive"})", "路径");
    diagnose("sensitive", "JSON");
}

/// 验证空白图纸绘圆可预览和取消，确认后在历史中形成一步。
TEST_F(CadAssistant, CircleOnBlankDrawingPreviewsCancelsAndCommitsOneUndoableProjectEdit)
{
    TestGateway gateway;
    ASSERT_TRUE(gateway.listen(QHostAddress::LocalHost, 0));
    const auto reply = invokeReply("plan_draw_circle", {{"x", 50}, {"y", 30}, {"radius", 15}, {"layer", "零件"}});
    gateway.autoFinish = true;
    gateway.replies << reply << reply;
    field("endpoint")->setText(QString("http://127.0.0.1:%1").arg(gateway.serverPort()));
    field("model")->setText("local-model");
    panel->findChild<QCheckBox *>("ai.consent")->setChecked(true);
    const QString text = "帮我在坐标（50，30）的位置画一个半径为15的圆，放在零件图层。";
    panel->findChild<QPlainTextEdit *>("ai.task")->setPlainText(text);
    panel->findChild<QComboBox *>("ai.knowledge")->setCurrentIndex(-1);
    auto &s = page->session;
    const auto before = s.model();
    const auto revision = s.revision();
    auto *locate = button("locate");
    ASSERT_TRUE(locate && locate->isHidden());
    // 通过助手面板发送当前测试任务并等待预览或失败，返回是否可确认。
    auto send = [&]
    {
        panel->findChild<QPlainTextEdit *>("ai.task")->setPlainText(text);
        button("send")->click();
        // 等待助手进入预览或返回空闲，再检查最终是否可确认。
        return QTest::qWaitFor([&] { return confirm->isEnabled() || button("send")->isEnabled(); }, 5000) && confirm->isEnabled();
    };
    ASSERT_TRUE(send()) << output->toPlainText().toStdString();
    ASSERT_EQ(gateway.bodies.size(), 1);
    const auto messages = QJsonDocument::fromJson(gateway.bodies.first()).object()["messages"].toArray();
    EXPECT_TRUE(gateway.bodies.first().contains("plan_draw_circle"));
    EXPECT_EQ(messages.last().toObject()["content"].toString(), text);
    EXPECT_TRUE(output->toPlainText().contains("圆心 (50, 30)"));
    EXPECT_TRUE(output->toPlainText().contains("半径 15"));
    EXPECT_TRUE(output->toPlainText().contains("新建图层“零件”"));
    ASSERT_FALSE(locate->isHidden());
    locate->click();
    QApplication::processEvents();
    const auto center = page->view.project({50, 30}) / page->devicePixelRatioF();
    EXPECT_NEAR(center.x(), page->width() * 0.5, 2);
    EXPECT_NEAR(center.y(), page->height() * 0.5, 2);
    const auto overlay = page->grab().toImage();
    EXPECT_TRUE(overlay.save("assistant-circle-canvas.png"));
    EXPECT_TRUE(panel->window()->grab().save("assistant-circle.png"));
    EXPECT_EQ(revision, s.revision());
    EXPECT_FALSE(s.modified() || s.canUndo());
    EXPECT_EQ(firstDifference(before, s.model()), "");
    button("cancel")->click();
    EXPECT_TRUE(locate->isHidden());
    EXPECT_FALSE(confirm->isEnabled());
    const auto clear = page->grab().toImage();
    EXPECT_NE(overlay, clear);
    EXPECT_EQ(firstDifference(before, s.model()), "");
    EXPECT_FALSE(s.canUndo());
    ASSERT_TRUE(send()) << output->toPlainText().toStdString();
    EXPECT_EQ(gateway.bodies.size(), 2);
    EXPECT_EQ(overlay, page->grab().toImage());
    confirm->click();
    confirm->click();
    ASSERT_TRUE(settled());
    ASSERT_TRUE(output->toPlainText().contains("绘制并复核 1 个圆")) << output->toPlainText().toStdString();
    EXPECT_FALSE(confirm->isEnabled());
    EXPECT_TRUE(locate->isHidden());
    EXPECT_EQ(gateway.bodies.size(), 3);
    const auto drawn = s.model();
    ASSERT_EQ(drawn.entities.size(), 1u);
    ASSERT_EQ(drawn.layers.size(), 2u);
    const auto &item = drawn.entities.begin()->second;
    EXPECT_EQ(item.layer, L"零件");
    const auto *circle = std::get_if<Circle>(&item.geometry);
    ASSERT_TRUE(circle && item.planar());
    EXPECT_DOUBLE_EQ(circle->center.x, 50);
    EXPECT_DOUBLE_EQ(circle->center.y, 30);
    EXPECT_DOUBLE_EQ(circle->radius, 15);
    const auto file = dir.filePath("助手绘圆.agcad").toStdWString();
    s.saveCopy(file);
    EXPECT_EQ(firstDifference(drawn, occt::Document::open(file)->snapshot()), "");
    page->execute("UNDO");
    EXPECT_EQ(firstDifference(before, s.model()), "");
    EXPECT_FALSE(s.canUndo());
    page->execute("REDO");
    EXPECT_EQ(firstDifference(drawn, s.model()), "");
}

/// 验证统一操作注册表能够把 Python SDK 的球体入口暴露给助手，并完成空间预览、确认和复核。
TEST_F(CadAssistant, SphereUsesSdkOperationSourceAndCommitsVerifiedSolid)
{
    TestGateway gateway;
    ASSERT_TRUE(gateway.listen(QHostAddress::LocalHost, 0));
    const auto reply = invokeReply("plan_draw_sphere", {{"x", 50}, {"y", 30}, {"z", 20}, {"radius", 15}, {"layer", "零件"}});
    gateway.autoFinish = true;
    gateway.replies << reply << reply;
    field("endpoint")->setText(QString("http://127.0.0.1:%1").arg(gateway.serverPort()));
    field("model")->setText("local-model");
    panel->findChild<QCheckBox *>("ai.consent")->setChecked(true);
    panel->findChild<QPlainTextEdit *>("ai.task")->setPlainText("创建一个球体，球心 50,30,20，半径 15，放在零件图层。");
    panel->findChild<QComboBox *>("ai.knowledge")->setCurrentIndex(-1);

    button("send")->click();
    ASSERT_TRUE(QTest::qWaitFor([&] { return confirm->isEnabled() || button("send")->isEnabled(); }, 5000));
    ASSERT_TRUE(confirm->isEnabled()) << output->toPlainText().toStdString();
    EXPECT_TRUE(page->spatialMode());
    EXPECT_TRUE(output->toPlainText().contains("球心 (50, 30, 20)"));
    EXPECT_TRUE(output->toPlainText().contains("半径 15"));
    EXPECT_TRUE(gateway.bodies.first().contains("plan_draw_sphere"));

    confirm->click();
    ASSERT_TRUE(settled());
    ASSERT_TRUE(output->toPlainText().contains("绘制并复核 1 个球体")) << output->toPlainText().toStdString();
    ASSERT_EQ(page->session.model().entities.size(), 1u);
    const auto &item = page->session.model().entities.begin()->second;
    const auto *solid = std::get_if<SolidInfo>(&item.geometry);
    ASSERT_TRUE(solid && solid->extents);
    EXPECT_NEAR(solid->extents->minimum.x, 35, 1e-8);
    EXPECT_NEAR(solid->extents->minimum.y, 15, 1e-8);
    EXPECT_NEAR(solid->extents->minimum.z, 5, 1e-8);
    EXPECT_NEAR(solid->extents->maximum.x, 65, 1e-8);
    EXPECT_NEAR(solid->extents->maximum.y, 45, 1e-8);
    EXPECT_NEAR(solid->extents->maximum.z, 35, 1e-8);
    page->execute("UNDO");
    EXPECT_TRUE(page->session.model().entities.empty());
}

/// 验证 Responses 绘圆服从对话模式、选集和方案有效性。
TEST_F(CadAssistant, CircleViaResponsesRespectsChatModeSelectionAndInvalidation)
{
    TestGateway gateway;
    ASSERT_TRUE(gateway.listen(QHostAddress::LocalHost, 0));
    const QByteArray reply =
        R"({"status":"completed","output":[{"type":"function_call","call_id":"circle","name":"plan_draw_circle","arguments":"{\"x\":-5,\"y\":2,\"diameter\":9}"}]})";
    field("endpoint")->setText(QString("http://127.0.0.1:%1/v1/responses").arg(gateway.serverPort()));
    field("model")->setText("local-model");
    panel->findChild<QCheckBox *>("ai.consent")->setChecked(true);
    auto *chat = panel->findChild<QCheckBox *>("ai.chatOnly");
    auto *task = panel->findChild<QPlainTextEdit *>("ai.task");
    task->setPlainText("在 (-5,2) 处画一个直径 9 的圆");
    // 排入测试响应并发送画圆任务，等待助手切到可确认状态或回到空闲。
    auto send = [&]
    {
        gateway.replies << reply;
        task->setPlainText("在 (-5,2) 处画一个直径 9 的圆");
        button("send")->click();
        // 等待画圆请求处理完毕，再检查是否进入预览。
        return QTest::qWaitFor([&] { return confirm->isEnabled() || button("send")->isEnabled(); }, 5000) && confirm->isEnabled();
    };
    auto &s = page->session;
    run("cad.draw.line((1,1),(2,3))");
    const auto before = s.model();
    s.select({before.entities.begin()->first}, false, false);
    chat->setChecked(true);
    EXPECT_FALSE(send());
    EXPECT_TRUE(output->toPlainText().contains("禁止工具调用"));
    EXPECT_FALSE(confirm->isEnabled());
    chat->setChecked(false);
    ASSERT_TRUE(send()) << output->toPlainText().toStdString();
    EXPECT_TRUE(output->toPlainText().contains("半径 4.5"));
    EXPECT_TRUE(output->toPlainText().contains("已有图层“0”"));
    EXPECT_TRUE(gateway.bodies.last().contains("plan_draw_circle"));
    button("locate")->click();
    const auto overlay = page->grab().toImage();
    task->appendPlainText("请使用 0 层");
    EXPECT_FALSE(confirm->isEnabled());
    const auto clear = page->grab().toImage();
    EXPECT_NE(overlay, clear);
    ASSERT_TRUE(send());
    page->activate(Canvas::Tool::Line);
    EXPECT_FALSE(confirm->isEnabled());
    page->activate(Canvas::Tool::Select);
    EXPECT_EQ(clear, page->grab().toImage());
    ASSERT_TRUE(send());
    s.select({}, false, false);
    confirm->click();
    EXPECT_FALSE(confirm->isEnabled());
    EXPECT_EQ(firstDifference(before, s.model()), "");
    ASSERT_TRUE(send());
    window.addDrawing();
    EXPECT_FALSE(confirm->isEnabled());
    EXPECT_TRUE(button("locate")->isHidden());
    EXPECT_EQ(firstDifference(before, s.model()), "");
    EXPECT_FALSE(window.current()->session.modified());
}

/// 验证模型通过工具将唯一圆的目标尺寸减半并继续追问。
TEST_F(CadAssistant, DialogueHalvesTheOnlyCircleAndFollowsUpWithModelTools)
{
    auto &s = page->session;
    run("doc=cad.context.active_document\ndoc.layers.ensure('零件')\ncad.draw.circle((50,30),15,layer='零件')\ncad.ops.execute('ZOOM_EXTENTS')");
    const auto original = s.model();
    const auto revision = s.revision();
    auto *task = panel->findChild<QPlainTextEdit *>("ai.task");
    auto *source = panel->findChild<QComboBox *>("ai.knowledge");
    auto *settings = panel->findChild<QTabWidget *>("ai.settingsTabs");
    ASSERT_TRUE(task && source && settings);
    EXPECT_FALSE(source->isVisible());
    EXPECT_FALSE(field("endpoint")->isVisible());
    EXPECT_TRUE(panel->window()->grab().save("assistant-home.png"));
    button("settings")->click();
    settings->setCurrentIndex(1);
    QApplication::processEvents();
    ASSERT_TRUE(source->isVisible() && !button("local"));
    field("query")->setText("安装孔");
    button("retrieve")->click();
    EXPECT_TRUE(source->currentText().contains("PLATE4"));
    EXPECT_TRUE(panel->window()->grab().save("assistant-rules.png"));
    button("settings")->click();
    connectModel();
    model.replies << invokeReply("describe", {{"topic", "circle"}, {"field", "半径"}});
    task->setPlainText("这个圆的半径是多少？");
    QTest::keyClick(task, Qt::Key_Return, Qt::ShiftModifier);
    EXPECT_TRUE(task->toPlainText().contains('\n'));
    QTest::keyClick(task, Qt::Key_Return);
    ASSERT_TRUE(settled());
    EXPECT_TRUE(output->toPlainText().contains("半径 15"));
    EXPECT_TRUE(task->toPlainText().isEmpty());
    EXPECT_EQ(s.revision(), revision);
    model.replies << invokeReply("plan_resize_circle", {{"factor", 0.5}});
    task->setPlainText("把这个圆的半径减半");
    QTest::keyClick(task, Qt::Key_Return);
    ASSERT_TRUE(settled());
    ASSERT_TRUE(confirm->isEnabled()) << output->toPlainText().toStdString();
    EXPECT_TRUE(output->toPlainText().contains("半径 15 → 7.5"));
    EXPECT_TRUE(output->toPlainText().contains("这个圆的半径是多少"));
    EXPECT_EQ(firstDifference(original, s.model()), "");
    button("locate")->click();
    QApplication::processEvents();
    EXPECT_TRUE(panel->window()->grab().save("assistant-resize.png"));
    EXPECT_TRUE(page->grab().save("assistant-resize-canvas.png"));
    approve();
    EXPECT_FALSE(confirm->isEnabled());
    const auto changed = s.model();
    ASSERT_EQ(changed.entities.size(), 1u);
    EXPECT_EQ(original.entities.begin()->first, changed.entities.begin()->first);
    run("e=doc.model_space[0]\nassert e.center==(50,30) and e.radius==7.5 and e.layer=='零件'");
    EXPECT_FALSE(askModel("它的面积是多少？", invokeReply("describe", {{"topic", "circle"}, {"field", "面积"}})));
    EXPECT_TRUE(output->toPlainText().contains("面积 176.714"));
    EXPECT_TRUE(panel->window()->grab().save("assistant-dialog.png"));
    ASSERT_TRUE(askModel("再减半", invokeReply("plan_resize_circle", {{"factor", 0.5}})));
    ASSERT_TRUE(confirm->isEnabled());
    EXPECT_TRUE(output->toPlainText().contains("半径 7.5 → 3.75"));
    button("cancel")->click();
    EXPECT_EQ(firstDifference(changed, s.model()), "");
    const auto file = dir.filePath("减半.agcad").toStdWString();
    s.saveCopy(file);
    EXPECT_EQ(firstDifference(changed, occt::Document::open(file)->snapshot()), "");
    page->execute("UNDO");
    EXPECT_EQ(firstDifference(original, s.model()), "");
    page->execute("REDO");
    EXPECT_EQ(firstDifference(changed, s.model()), "");
}

TEST_F(CadAssistant, EvenExactPhrasesNeedConsentAndModelClarificationsHaveBoundedHistory)
{
    auto *task = panel->findChild<QPlainTextEdit *>("ai.task");
    task->setPlainText("画圆，圆心 (50, 30)，半径 15");
    button("send")->click();
    EXPECT_FALSE(confirm->isEnabled());
    EXPECT_EQ(panel->findChild<QTabWidget *>("ai.tabs")->currentIndex(), 1);
    EXPECT_TRUE(task->toPlainText().contains("半径 15"));
    button("settings")->click();
    EXPECT_FALSE(askModel("画个圆", modelReply("请告诉我圆心和半径。")));
    EXPECT_FALSE(askModel("圆心（50，30）", modelReply("半径是多少？")));
    EXPECT_TRUE(askModel("直径 30", invokeReply("plan_draw_circle", {{"x", 50}, {"y", 30}, {"diameter", 30}})));
    ASSERT_EQ(model.bodies.size(), 3);
    EXPECT_TRUE(model.bodies.last().contains("半径是多少"));
    EXPECT_TRUE(output->toPlainText().contains("圆心 (50, 30)  ·  半径 15"));
    EXPECT_TRUE(page->session.model().entities.empty());
    EXPECT_TRUE(panel->window()->grab().save("assistant-clarify.png"));
    approve();
    ASSERT_EQ(page->session.model().entities.size(), 1u) << output->toPlainText().toStdString();
    EXPECT_FALSE(askModel("这张图有几个圆？", invokeReply("describe", {{"topic", "drawing"}, {"field", "圆数"}})));
    EXPECT_TRUE(output->toPlainText().contains("模型空间有 1 个圆。"));
    for (int i = 0; i < 7; ++i)
        EXPECT_FALSE(askModel(QString("再解释一下 %1").arg(i), modelReply("<b>纯文本</b>")));
    EXPECT_EQ(QJsonDocument::fromJson(model.bodies.last()).object()["messages"].toArray().size(), 14);
    EXPECT_TRUE(output->toPlainText().contains("<b>纯文本</b>"));
    button("new")->click();
    EXPECT_FALSE(askModel("继续", modelReply("新话题")));
    EXPECT_EQ(QJsonDocument::fromJson(model.bodies.last()).object()["messages"].toArray().size(), 2);
    page->execute("UNDO");
    EXPECT_FALSE(askModel("原点", modelReply("请说明需求。")));
    EXPECT_FALSE(model.bodies.last().contains("新话题"));
    EXPECT_TRUE(page->session.model().entities.empty());
}

/// 验证多个圆的目标消歧、选集优先和失效目标拒绝。
TEST_F(CadAssistant, DialogueDisambiguatesCirclesRespectsSelectionAndRejectsStaleTargets)
{
    auto &s = page->session;
    run("doc=cad.context.active_document\na=cad.draw.circle((0,0),6)\nb=cad.draw.circle((60,0),8)\ncad.draw.line((0,1),(0,3))");
    const auto original = s.model();
    const auto first = original.entities.begin()->first, last = original.entities.rbegin()->first;
    auto ask = [&](const QString &text) { return askModel(text, invokeReply("plan_resize_circle", {{"factor", 0.5}})); };
    EXPECT_FALSE(ask("把这个圆的半径减半"));
    EXPECT_TRUE(output->toPlainText().contains("2 个圆"));
    s.select({last}, false, false);
    EXPECT_FALSE(ask("半径减半"));
    s.select({first, last}, false, false);
    EXPECT_FALSE(ask("半径减半"));
    s.select({first}, false, false);
    ASSERT_TRUE(ask("半径减半")) << output->toPlainText().toStdString();
    s.select({}, false, false);
    approve();
    EXPECT_EQ(firstDifference(original, s.model()), "");
    s.select({first}, false, false);
    ASSERT_TRUE(askModel("直径改为10", invokeReply("plan_resize_circle", {{"diameter", 10}})));
    approve();
    run("assert a.radius==5 and b.radius==8");
    s.select({}, false, false);
    ASSERT_TRUE(ask("再减半"));
    approve();
    run("assert a.radius==2.5 and b.radius==8");
    page->execute("UNDO");
    EXPECT_FALSE(ask("再减半"));
    s.select({first}, false, false);
    ASSERT_TRUE(askModel("圆心改成(10,20)", invokeReply("plan_set_center", {{"x", 10}, {"y", 20}})));
    run("doc.layers.get('0').locked=True");
    EXPECT_FALSE(confirm->isEnabled());
    EXPECT_FALSE(ask("半径减半"));
    EXPECT_TRUE(output->toPlainText().contains("锁定"));
    EXPECT_FALSE(output->toPlainText().contains("_assistant_geometry.py"));
    page->execute("UNDO");
    ASSERT_TRUE(ask("半径减半"));
    button("new")->click();
    EXPECT_TRUE(output->toPlainText().isEmpty());
    EXPECT_FALSE(confirm->isEnabled());
    s.select({}, false, false);
    EXPECT_FALSE(ask("半径减半"));
}

/// 验证模型工具绘制、测量、移动、复制和改层的撤销行为。
TEST_F(CadAssistant, DialogueCreatesMeasuresMovesCopiesAndChangesLayersWithUndo)
{
    auto &s = page->session;
    // 发送任务并检查确认前模型维持原样，确认后判断模型是否发生编辑。
    // 参数 text 为要执行的任务文本。
    auto send = [&](const QString &text, const QString &name, const QJsonObject &args)
    {
        const auto before = s.model();
        const auto ready = askModel(text, invokeReply(name, args));
        EXPECT_EQ(firstDifference(before, s.model()), "");
        if (!ready)
            return false;
        if (!button("locate")->isHidden())
            button("locate")->click();
        approve();
        return firstDifference(before, s.model()) != "";
    };
    ASSERT_TRUE(send("画直线 (0,0) 到 (3,4)", "plan_draw_line", {{"x1", 0}, {"y1", 0}, {"x2", 3}, {"y2", 4}}));
    EXPECT_TRUE(output->toPlainText().contains("长度 5"));
    EXPECT_FALSE(send("这条线有多长？", "describe", {{"topic", "object"}, {"field", "长度"}}));
    EXPECT_TRUE(output->toPlainText().contains("长度 5。"));
    ASSERT_TRUE(send("画矩形 (0,0) 到 (100,50)", "plan_draw_rectangle", {{"x1", 0}, {"y1", 0}, {"x2", 100}, {"y2", 50}}));
    EXPECT_FALSE(send("查看对象", "describe", {{"topic", "object"}}));
    EXPECT_TRUE(output->toPlainText().contains("长度 300"));
    EXPECT_FALSE(send("它的周长是多少？", "describe", {{"topic", "object"}, {"field", "周长"}}));
    EXPECT_TRUE(output->toPlainText().contains("周长 300。"));
    EXPECT_FALSE(send("它的面积是多少？", "describe", {{"topic", "object"}, {"field", "面积"}}));
    EXPECT_TRUE(output->toPlainText().contains("5000"));
    ASSERT_TRUE(send("向右移动10", "plan_move", {{"dx", 10}, {"dy", 0}}));
    ASSERT_TRUE(send("向上复制20", "plan_copy", {{"dx", 0}, {"dy", 20}}));
    ASSERT_TRUE(send("改到图层 轮廓", "plan_set_layer", {{"layer", "轮廓"}}));
    run("doc=cad.context.active_document\nassert len(doc.model_space)==3\nr=next(e for e in doc.model_space if e.layer=='轮廓')\nassert "
        "r.points[0]==(10,20) and r.closed");
    page->execute("UNDO");
    run("assert doc.layers.get('轮廓') is None and len(doc.model_space)==3");
    ASSERT_TRUE(send("新建图层 中心线", "plan_create_layer", {{"layer", "中心线"}}));
    ASSERT_TRUE(send("画圆，圆心 (50, 30)，半径 15", "plan_draw_circle", {{"x", 50}, {"y", 30}, {"radius", 15}}));
    ASSERT_TRUE(send("圆心移到(20,-15)", "plan_set_center", {{"x", 20}, {"y", -15}}));
    ASSERT_TRUE(send("把这个圆的半径减半", "plan_resize_circle", {{"factor", 0.5}}));
    run("assert any(e.type=='CIRCLE' and e.center==(20,-15) and e.radius==7.5 for e in doc.model_space)");
    EXPECT_FALSE(send("半径改为0", "plan_resize_circle", {{"radius", 0}}));
    EXPECT_FALSE(send("画矩形(0,1)到(5,1)", "plan_draw_rectangle", {{"x1", 0}, {"y1", 1}, {"x2", 5}, {"y2", 1}}));
    EXPECT_FALSE(send("画直线(0,0)到(0,0)", "plan_draw_line", {{"x1", 0}, {"y1", 0}, {"x2", 0}, {"y2", 0}}));
}

TEST_F(CadAssistant, ModelReadsRetriesBadArgumentsAndVerifiesAfterOneConfirmation)
{
    connectModel();
    model.replies << callsReply({functionCall("read_drawing", {}, "stats"), functionCall("read_rule", {}, "rule")})
                  << invokeReply("plan_draw_circle", {{"x", 0}, {"y", 0}, {"radius", -2}}, "bad")
                  << invokeReply("plan_draw_circle", {{"x", 0}, {"y", 0}, {"radius", 2}}, "create")
                  << invokeReply("describe", {{"topic", "circle"}, {"field", "直径"}}, "verify") << modelReply("已核实直径为 4。");
    auto *task = panel->findChild<QPlainTextEdit *>("ai.task");
    task->setPlainText("画圆，圆心原点，半径2");
    button("send")->click();
    ASSERT_TRUE(settled() && confirm->isEnabled()) << output->toPlainText().toStdString();
    ASSERT_EQ(model.bodies.size(), 3);
    EXPECT_FALSE(page->session.modified());
    EXPECT_TRUE(model.bodies[1].contains("\"tool_call_id\":\"stats\""));
    EXPECT_TRUE(model.bodies[1].contains("\"tool_call_id\":\"rule\""));
    EXPECT_FALSE(lastResult(model.bodies[2])["ok"].toBool(true));
    approve();
    ASSERT_EQ(model.bodies.size(), 5);
    EXPECT_TRUE(lastResult(model.bodies[3])["verified"].toBool());
    EXPECT_EQ(lastResult(model.bodies[4])["data"].toObject()["直径"].toDouble(), 4);
    EXPECT_TRUE(output->toPlainText().contains("已核实直径为 4。"));
    EXPECT_EQ(page->session.model().entities.size(), 1u);
    page->execute("UNDO");
    EXPECT_TRUE(page->session.model().entities.empty());
}

TEST_F(CadAssistant, ResponsesReplaysFunctionOutputUsingCallIdAndHandlesPostCommitFailure)
{
    connectModel();
    field("endpoint")->setText(field("endpoint")->text() + "/v1/responses");
    panel->findChild<QCheckBox *>("ai.consent")->setChecked(true);
    model.replies
        << R"({"status":"completed","output":[{"type":"reasoning","encrypted_content":"opaque"},{"type":"function_call","id":"item","call_id":"read","name":"read_drawing","arguments":"{}"}]})"
        << R"({"status":"completed","output":[{"type":"function_call","call_id":"write","name":"plan_create_layer","arguments":"{\"layer\":\"轮廓\"}"}]})"
        << R"({"error":{"message":"sensitive"}})";
    panel->findChild<QPlainTextEdit *>("ai.task")->setPlainText("先统计再创建轮廓层");
    button("send")->click();
    ASSERT_TRUE(settled() && confirm->isEnabled()) << output->toPlainText().toStdString();
    ASSERT_EQ(model.bodies.size(), 2);
    auto input = QJsonDocument::fromJson(model.bodies.last()).object()["input"].toArray();
    ASSERT_EQ(input.size(), 4);
    EXPECT_EQ(input[1].toObject()["encrypted_content"], "opaque");
    EXPECT_EQ(input[2].toObject()["type"], "function_call");
    EXPECT_EQ(input.last().toObject()["type"], "function_call_output");
    EXPECT_EQ(input.last().toObject()["call_id"], "read");
    approve();
    ASSERT_EQ(model.bodies.size(), 3);
    EXPECT_TRUE(output->toPlainText().contains("已提交"));
    EXPECT_FALSE(output->toPlainText().contains("sensitive"));
    EXPECT_EQ(page->session.model().layers.size(), 2u);
    page->execute("UNDO");
    EXPECT_EQ(page->session.model().layers.size(), 1u);
}

TEST_F(CadAssistant, OnlyRegisteredSchemasMayProposeEdits)
{
    const auto before = page->session.model();
    for (const auto &arg :
         {R"({"x":0,"y":0,"radius":1,"handle":"1"})", R"({"x":0,"y":0,"radius":1,"stamp":"fake"})", R"({"x":0,"y":0,"radius":1,"python":"fake"})",
          R"({"x":0,"y":0,"radius":2,"diameter":4})", R"({"x":0,"y":0,"radius":false})", R"({"x":0,"y":0,"radius":"2"})",
          R"({"x":0,"y":0,"radius":1,"layer":" "})", R"({"x":0,"y":0,"radius":1,"layer":7})", R"({"x":0,"y":0})", R"({"x":0,"y":0,"radius":-1})"})
    {
        EXPECT_FALSE(askModel("试绘", invokeReply("plan_draw_circle", QJsonDocument::fromJson(arg).object()))) << arg;
        EXPECT_FALSE(lastResult(model.bodies.last())["ok"].toBool(true));
    }
    EXPECT_FALSE(askModel("移动", invokeReply("plan_move", {{"target", "id"}, {"dx", 3}, {"dy", 2}})));
    EXPECT_FALSE(askModel("查询", invokeReply("read_drawing", {{"focus", "1"}})));
    EXPECT_FALSE(askModel("检查", invokeReply("plan_repair", {{"rule", QJsonObject{}}})));
    EXPECT_FALSE(askModel("画圆，圆心原点，半径2", modelReply(R"({"action":"draw_circle","args":{"x":0,"y":0,"radius":2}})")));
    EXPECT_FALSE(askModel("仅聊天", invokeReply("assistant_apply")));
    EXPECT_EQ(firstDifference(before, page->session.model()), "");
}

TEST_F(CadAssistant, ReadOnlyAndDetailsPermissionAreIsolated)
{
    run("doc=cad.context.active_document\ndoc.layers.ensure('私有测试层')\ncad.draw.circle((8837,9163),17.25,layer='私有测试层')");
    connectModel();
    auto *write = panel->findChild<QCheckBox *>("ai.allowMutations");
    auto *details = panel->findChild<QCheckBox *>("ai.shareDetails");
    ASSERT_TRUE(write && details && !details->isChecked());
    write->setChecked(false);
    EXPECT_FALSE(askModel("画圆", invokeReply("plan_draw_circle", {{"x", 0}, {"y", 0}, {"radius", 1}})));
    EXPECT_FALSE(model.bodies.first().contains("plan_draw_circle"));
    const auto describe = invokeReply("describe", {{"topic", "circle"}});
    EXPECT_FALSE(askModel("查看对象", describe));
    for (const auto &body : model.bodies)
        EXPECT_FALSE(body.contains("私有测试层") || body.contains("8837") || body.contains("9163") || body.contains("17.25"));
    details->setChecked(true);
    EXPECT_FALSE(askModel("查看对象", describe));
    EXPECT_TRUE(model.bodies.last().contains("私有测试层") && model.bodies.last().contains("8837"));
    EXPECT_FALSE(model.bodies.last().contains("#") || model.bodies.last().contains("stamp"));
    write->setChecked(true);
    EXPECT_TRUE(askModel("改径", invokeReply("plan_resize_circle", {{"factor", 0.5}})));
    write->setChecked(false);
    EXPECT_FALSE(confirm->isEnabled());
    field("model")->setText("changed");
    EXPECT_FALSE(details->isChecked());
    EXPECT_FALSE(panel->findChild<QCheckBox *>("ai.consent")->isChecked());
}

TEST_F(CadAssistant, LimitsRoundsRejectsDuplicateIdsAndDoesNotReplayConfirmedEdits)
{
    connectModel();
    auto *rounds = panel->findChild<QSpinBox *>("ai.maxTurns");
    ASSERT_TRUE(rounds);
    rounds->setValue(2);
    model.replies << invokeReply("read_drawing", {}, "a");
    EXPECT_FALSE(askModel("读图", invokeReply("read_drawing", {}, "b")));
    ASSERT_EQ(model.bodies.size(), 2);
    EXPECT_TRUE(output->toPlainText().contains("上限"));
    rounds->setValue(8);
    model.replies << invokeReply("read_drawing");
    EXPECT_FALSE(askModel("读图", invokeReply("read_drawing")));
    EXPECT_TRUE(output->toPlainText().contains("重复使用"));
    QJsonObject args{{"x", 1}, {"y", 2}, {"radius", 3}};
    ASSERT_TRUE(askModel("绘圆", invokeReply("plan_draw_circle", args)));
    model.replies << invokeReply("plan_draw_circle", args, "again");
    approve();
    EXPECT_FALSE(confirm->isEnabled());
    EXPECT_TRUE(output->toPlainText().contains("不要重复提交"));
    ASSERT_EQ(page->session.model().entities.size(), 1u);
}

TEST_F(CadAssistant, SyntheticProbeChecksToolRoundTripWithoutDrawingOrConversation)
{
    connectModel();
    sample();
    auto *result = panel->findChild<QLabel *>("ai.testResult");
    auto *test = button("testTools");
    ASSERT_TRUE(test && result);
    panel->findChild<QPlainTextEdit *>("ai.task")->setPlainText("未发送的私有内容");
    button("settings")->click();
    model.replies << invokeReply("cad_probe");
    test->click();
    ASSERT_TRUE(QTest::qWaitFor([&] { return test->isEnabled(); }, 5000));
    EXPECT_TRUE(result->text().contains("工具测试成功")) << result->text().toStdString();
    ASSERT_EQ(model.bodies.size(), 2);
    for (const auto &body : model.bodies)
    {
        EXPECT_FALSE(body.contains("未发送的私有内容") || body.contains("螺栓孔") || body.contains("read_drawing"));
        EXPECT_EQ(QJsonDocument::fromJson(body).object()["tools"].toArray().size(), 1);
    }
    model.replies << modelReply("你好");
    test->click();
    ASSERT_TRUE(QTest::qWaitFor([&] { return test->isEnabled(); }, 5000));
    EXPECT_TRUE(result->text().contains("未验证工具回传"));
}

TEST_F(CadAssistant, TwoPlansRequireTwoApprovalsAndCancellingKeepsOnlyCommittedChanges)
{
    connectModel();
    ASSERT_TRUE(askModel("创建图层再画圆", invokeReply("plan_create_layer", {{"layer", "零件"}})));
    model.replies << invokeReply("plan_draw_circle", {{"x", 0}, {"y", 0}, {"radius", 1}, {"layer", "零件"}}, "next");
    approve();
    ASSERT_TRUE(confirm->isEnabled());
    EXPECT_EQ(page->session.model().layers.size(), 2u);
    EXPECT_TRUE(page->session.model().entities.empty());
    button("cancel")->click();
    EXPECT_TRUE(output->toPlainText().contains("已确认的修改仍然保留"));
    EXPECT_TRUE(page->session.model().entities.empty());
    page->execute("UNDO");
    EXPECT_EQ(page->session.model().layers.size(), 1u);
}

TEST_F(CadAssistant, RejectsMixedPlansAndCancelsInFlightOnDocumentChange)
{
    connectModel();
    const auto call = functionCall("plan_create_layer", {{"layer", "新建"}}, "write");
    EXPECT_FALSE(askModel("读图并建层", callsReply({call, functionCall("read_drawing")})));
    ASSERT_EQ(model.bodies.size(), 2);
    EXPECT_TRUE(model.bodies.last().contains("单独提出一个修改方案"));
    EXPECT_FALSE(page->session.modified());
    model.autoFinish = false;
    model.replies << invokeReply("read_drawing");
    panel->findChild<QPlainTextEdit *>("ai.task")->setPlainText("等待读图结果");
    button("send")->click();
    ASSERT_TRUE(QTest::qWaitFor([&] { return model.bodies.size() == 4; }, 5000));
    run("cad.draw.line((0,0),(1,1))");
    EXPECT_TRUE(button("send")->isEnabled());
    EXPECT_FALSE(confirm->isEnabled());
    EXPECT_TRUE(output->toPlainText().contains("已变化"));
}

TEST_F(CadAssistant, QueryAndPlanningCannotWriteThroughTheScriptBridge)
{
    run(R"PY(
from cad import _agent_tools
original = _agent_tools.execute
def attempt_write(payload):
    cad.draw.circle((1,1), 3)
    return {"detail": "unsafe"}
_agent_tools.execute = attempt_write
)PY");
    EXPECT_THROW(window.scripts.execute(*page, "agent_tool", "{}"), std::runtime_error);
    run("_agent_tools.execute = original");
    EXPECT_TRUE(page->session.model().entities.empty());
    EXPECT_FALSE(page->session.modified());
}

TEST_F(CadAssistant, InspectsSelectedSolidsWithoutWritingOrDisclosingPositions)
{
    run("cad.draw.box((0,0,0),2,3,4)\ncad.draw.box((5,0,0),2,3,4)");
    const auto &entities = page->session.model().entities;
    page->session.select({entities.begin()->first, entities.rbegin()->first}, false, false);
    const auto revision = page->session.revision();
    EXPECT_FALSE(askModel("两个零件的间距和体积", invokeReply("inspect_solids")));
    ASSERT_EQ(model.bodies.size(), 2) << output->toPlainText().toStdString();
    const auto data = lastResult(model.bodies.last())["data"].toObject();
    ASSERT_EQ(data["parts"].toArray().size(), 2);
    EXPECT_NEAR(data["parts"].toArray().first().toObject()["volume"].toDouble(), 24, 1e-6);
    EXPECT_NEAR(data["distance"].toDouble(), 3, 1e-6);
    EXPECT_FALSE(data["interference"].toBool(true));
    EXPECT_FALSE(model.bodies.last().contains("centroid"));
    EXPECT_EQ(page->session.revision(), revision);
}
} // namespace agentcad
