#include "scripting/python_console.h"
#include "workspace/workspace.h"
#include <DockManager.h>
#include <DockWidget.h>
#include <FloatingDockContainer.h>
#include <QAction>
#include <QApplication>
#include <QDir>
#include <QDragEnterEvent>
#include <QFile>
#include <QLineEdit>
#include <QMenu>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QPointer>
#include <QProcess>
#include <QPushButton>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QToolBar>
#include <gtest/gtest.h>

namespace agentcad
{
/// 验证桌面启动需要 Python，并在编辑前导入 CAD SDK。
TEST(DesktopStartup, RequiresPythonAndImportsCadBeforeEditing)
{
    // 用临时副本模拟残缺的部署，避免移动正式构建内或用户正在使用的文件。
    QTemporaryDir stage;
    ASSERT_TRUE(stage.isValid());
    const QDir bin(QCoreApplication::applicationDirPath());
    // 把启动验证所需的单个文件复制到临时运行目录。
    // 参数 name 为可执行程序目录中的文件名。
    auto copy = [&](const QString &name) { return QFile::copy(bin.filePath(name), stage.filePath(name)); };
    // 启动临时目录下的程序执行自检，并核对退出码和错误输出。
    // 参数 code 为预期退出码，diagnostic 为预期标准错误子串，空指针时略过子串检查。
    auto check = [&](int code, const char *diagnostic)
    {
        QProcess process;
        process.setWorkingDirectory(stage.path());
        process.start(stage.filePath(CAD_PRODUCT_NAME ".exe"), {"--check-startup"});
        ASSERT_TRUE(process.waitForFinished(15000)) << process.errorString().toStdString();
        const auto errors = process.readAllStandardError();
        EXPECT_EQ(process.exitStatus(), QProcess::NormalExit);
        EXPECT_EQ(process.exitCode(), code) << errors.constData();
        if (diagnostic)
            EXPECT_TRUE(errors.contains(diagnostic)) << errors.constData();
    };

    ASSERT_TRUE(copy(CAD_PRODUCT_NAME ".exe"));
    check(1, "cad_python.dll");
    ASSERT_TRUE(copy("cad_python.dll"));
    check(1, "__init__.py");
    ASSERT_TRUE(QDir(stage.path()).mkpath("python/cad"));
    ASSERT_TRUE(copy("python/cad/__init__.py"));
    check(1, "_operation_registry.py");
    ASSERT_TRUE(copy("python/cad/_operation_registry.py"));
    check(1, "_host.py");

    ASSERT_TRUE(copy("python/cad/_host.py"));
    check(1, "_console.py");
    ASSERT_TRUE(copy("python/cad/_console.py"));
    check(1, "_recording.py");
    ASSERT_TRUE(copy("python/cad/_recording.py"));
    check(1, "hole_table.py");
    ASSERT_TRUE(copy("python/cad/hole_table.py"));
    check(1, "_assistant.py");
    ASSERT_TRUE(copy("python/cad/_assistant.py"));
    check(1, "_assistant_geometry.py");
    ASSERT_TRUE(copy("python/cad/_assistant_geometry.py"));
    check(1, "_agent_tools.py");
    ASSERT_TRUE(copy("python/cad/_agent_tools.py"));

    // 即使文件齐全也必须能执行导入。故障定位应保留 Python 异常原因。
    ASSERT_TRUE(QFile::remove(stage.filePath("python/cad/_host.py")));
    QFile broken(stage.filePath("python/cad/_host.py"));
    ASSERT_TRUE(broken.open(QIODevice::WriteOnly));
    ASSERT_GT(broken.write("raise RuntimeError('startup-import-failed')"), 0);
    broken.close();
    check(1, "startup-import-failed");
    ASSERT_TRUE(broken.remove());
    ASSERT_TRUE(copy("python/cad/_host.py"));
    check(0, nullptr);
}

/// 验证带尺寸的板件示例重开后仍包含原生标注。
TEST(PythonHost, DimensionedPlateExampleReopensWithNativeAnnotations)
{
    Workspace window;
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.resize(1550, 930);
    window.addDrawing();
    window.show();
    QApplication::processEvents();
    auto *page = window.current();
    auto &s = page->session;
    const auto original = s.model();
    const auto script = QString::fromWCharArray(AGENTCAD_TEST_SCRIPT_ROOT) + "/examples/dimensioned_plate.py";
    window.scripts.execute(*page, "script", script);
    ASSERT_EQ(s.model().entities.size(), 9u);
    ASSERT_EQ(s.model().blocks.at(L"安装孔_D12").references, 3);
    QTemporaryDir dir(QDir::currentPath() + "/dimensioned-XXXXXX");
    ASSERT_TRUE(dir.isValid());
    const auto path = dir.filePath("标注安装板.agcad");
    s.saveCopy(path.toStdWString());
    window.addDrawing(path);
    QApplication::processEvents();
    EXPECT_TRUE(window.current()->ready());
    EXPECT_EQ(firstDifference(s.model(), window.current()->session.model()), "");
    EXPECT_TRUE(window.grab().save("plate-reopened.png"));
    dir.setAutoRemove(false);
    page->execute("UNDO");
    EXPECT_EQ(firstDifference(s.model(), original), "");
}

/// 验证工程命令共享图纸历史并保留块引用。
TEST(PythonHost, EngineeringCommandsShareHistoryAndRetainBlockReferences)
{
    Workspace window;
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.addDrawing();
    window.show();
    QApplication::processEvents();
    auto *page = window.current();
    auto &session = page->session;
    // 用当前图纸的 Python 控制台按代码块执行测试源码。
    // 参数 text 为待执行的 Python 源码。
    auto run = [&](QString text) { return window.scripts.console(*page, text, true); };
    auto before = session.model();
    run(R"PY(
doc = cad.context.active_document
with doc.transaction("工程制图"):
    txt = cad.draw.text((1, 4), "安装板", 2)
    txt.set_text("安装板 A", rotation=15)
    assert txt.text == "安装板 A" and txt.position == (1, 4)
    assert cad.draw.dim_aligned((0, 0), (3, 4), (8, 4)).measurement == 5
    assert cad.draw.dim_linear((0, 0), (3, 4), (8, 4)).measurement == 3
    assert cad.draw.dim_radius((3, 3), (3, 6)).measurement == 3
    assert cad.draw.dim_diameter((3, 3), (6, 3)).measurement == 6
    hole = cad.draw.circle((3, 3), 3)
    doc.blocks.define("孔", (3, 3), [hole])
    ref = doc.blocks.insert("孔", (15, 5), 2, 45)
    doc.blocks.rename("孔", "定位")
    assert ref.block_name == "定位" and doc.blocks.get("定位").references == 1
    assert cad.ops.execute("ARRAY", entities=[ref], rows=2, columns=3, dx=6, dy=10).changed_count == 5
    assert cad.ops.execute("ARRAYPOLAR", entities=[hole], center=(0, 0), count=4).changed_count == 3
    assert cad.ops.execute("MIRROR", entities=[hole], first=(0, 0), second=(0, 1)).entity.center[0] < 0
    a = cad.draw.line((0, 0), (4, 0))
    b = cad.draw.line((10, -1), (10, 8))
    cad.ops.execute("EXTEND", target=a, boundaries=[b], pick=(4, 0))
    assert a.end == (10, 0)
    cad.ops.execute("FILLET", first=a, pick1=(1, 0), second=b, pick2=(10, 4), radius=2)
    assert abs(a.end[0] - 8) < 1e-8
)PY");
    const auto expected = session.model();
    EXPECT_EQ(expected.blocks.at(L"定位").references, 6);
    EXPECT_THROW(run("cad.draw.line((0, 0), (1, 1))\ndoc.blocks.delete('定位')"), std::runtime_error);
    EXPECT_EQ(firstDifference(expected, session.model()), "");
    page->execute("UNDO");
    EXPECT_EQ(firstDifference(before, session.model()), "");
    page->execute("REDO");
    EXPECT_EQ(firstDifference(expected, session.model()), "");
}

/// 验证控制台变量按图纸隔离，失败的提交逐次回滚。
TEST(PythonHost, ConsoleSharesNamesOnlyInsideOneDrawingAndRollsBackEachSubmission)
{
    Workspace window;
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.addDrawing();
    window.show();
    QApplication::processEvents();
    auto *page = window.current();
    auto &s = page->session;
    const auto initial = s.model();
    // 用控制台的单行入口提交 Python 输入。
    // 参数 text 为Python 输入行。
    auto line = [&](QString text) { return window.scripts.console(*page, text, false); };
    // 用控制台的多行入口执行 Python 代码块。
    // 参数 text 为Python 代码块。
    auto block = [&](QString text) { return window.scripts.console(*page, text, true); };
    EXPECT_EQ(line("2 + 3"), "5\n");
    EXPECT_EQ(line("_ * 3"), "15\n");
    EXPECT_EQ(line("import sys; print('警告', file=sys.stderr)"), "警告\n");
    EXPECT_TRUE(line("print('x' * 70000)").endsWith("本次输出已截断 …\n"));
    EXPECT_THROW(line("input()"), std::runtime_error);
    EXPECT_TRUE(line("doc = cad.context.active_document").isEmpty());
    EXPECT_EQ(line("len(doc.model_space)"), "0\n");
    EXPECT_FALSE(s.canUndo());
    line("hole = cad.draw.circle((4, 5), 2)");
    EXPECT_EQ(line("hole.radius"), "2.0\n");
    line("hole.radius = 7");
    EXPECT_EQ(line("hole.radius"), "7.0\n");
    page->execute("UNDO");
    EXPECT_EQ(line("hole.radius"), "2.0\n");
    page->execute("UNDO");
    EXPECT_EQ(firstDifference(s.model(), initial), "");
    EXPECT_THROW(line("hole.id"), std::runtime_error);
    EXPECT_EQ(block("for x in (1, 2, 3):\n    cad.draw.circle((x, 0), 1)\nprint('孔数', len(doc.model_space))"), "孔数 3\n");
    ASSERT_EQ(s.model().entities.size(), 3u);
    page->execute("UNDO");
    EXPECT_EQ(firstDifference(s.model(), initial), "");
    try
    {
        block("print('保留输出')\ncad.draw.line((0,0),(2,1))\n1 / 0");
        FAIL() << "Expected Python error";
    }
    catch (const std::runtime_error &error)
    {
        const auto message = QString::fromUtf8(error.what());
        EXPECT_TRUE(message.contains("保留输出") && message.contains("line 3") && message.contains("ZeroDivisionError")) << error.what();
    }
    EXPECT_THROW(block("cad.draw.circle((3,0),1)\ntry:\n    cad.draw.circle((0,0),-1)\nexcept Exception:\n    pass"), std::runtime_error);
    EXPECT_THROW(line("raise SystemExit(1)"), std::runtime_error);
    EXPECT_THROW(line("if :"), std::runtime_error);
    EXPECT_EQ(firstDifference(s.model(), initial), "");
    EXPECT_FALSE(s.modified());
    line("cad.retained_console_doc = doc");
    window.addDrawing();
    auto *other = window.current();
    EXPECT_THROW(window.scripts.console(*other, "doc.name", false), std::runtime_error);
    EXPECT_THROW(window.scripts.console(*other, "cad.retained_console_doc.name", false), std::runtime_error);
    EXPECT_EQ(window.scripts.console(*other, "print('另一个窗口')", false), "另一个窗口\n");
    EXPECT_EQ(line("len(doc.model_space)"), "0\n");
    window.scripts.forgetConsole(*page);
    EXPECT_THROW(line("doc.name"), std::runtime_error);
}

namespace
{
/// 取得测试窗口使用的 ADS 停靠管理器。
/// @param window 被测工作区。
ads::CDockManager *testDocks(Workspace &window)
{
    window.setAttribute(Qt::WA_DontShowOnScreen);
    auto *docks = qobject_cast<ads::CDockManager *>(window.centralWidget());
    QObject::connect(docks, &ads::CDockManager::floatingWidgetCreated,
                     // 设置测试停靠面板在屏幕外运行。
                     // 参数 frame 为测试窗口中的停靠面板容器。
                     [](ads::CFloatingDockContainer *frame) { frame->setAttribute(Qt::WA_DontShowOnScreen); });
    return docks;
}

// 走 Qt 与粘贴共用的 insertFromMimeData 路径，测试期间不读写用户剪贴板。
/// 向指定编辑区模拟文本拖放。
/// @param edit 接收文本的编辑器。
/// @param source 拖放的源码文本。
void dropText(QPlainTextEdit *edit, const QString &source)
{
    QMimeData data;
    data.setText(source);
    QDragEnterEvent enter(QPoint(7, 7), Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(edit->viewport(), &enter);
    ASSERT_TRUE(enter.isAccepted());
    QDropEvent drop(QPointF(7, 7), Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(edit->viewport(), &drop);
    ASSERT_TRUE(drop.isAccepted());
}
} // namespace

/// 验证 Python 控制台有独立历史，多行粘贴后须显式运行。
TEST(PythonHost, ConsoleWindowSeparatesCadHistoryAndRunsPastedBlocksOnlyOnRequest)
{
    Workspace window;
    auto *docks = testDocks(window);
    window.addDrawing();
    window.show();
    QApplication::processEvents();
    auto *open = window.findChild<QAction *>("action.pythonConsole");
    auto *menu = window.findChild<QMenu *>("pythonMenu");
    auto *bar = window.findChild<QToolBar *>("cadTools");
    auto *native = docks->findDockWidget("cad.console");
    ASSERT_TRUE(open && menu && bar && native);
    ASSERT_TRUE(menu->actions().contains(open));
    ASSERT_TRUE(bar->widgetForAction(open));
    EXPECT_EQ(open->shortcut(), QKeySequence("Ctrl+Shift+P"));
    auto *cadInput = native->findChild<QLineEdit *>("command");
    auto *history = native->findChild<QPlainTextEdit *>();
    ASSERT_TRUE(cadInput && history);
    cadInput->setText("MOVE 4,");
    const auto before = history->toPlainText();
    QTest::mouseClick(bar->widgetForAction(open), Qt::LeftButton);
    QApplication::processEvents();
    auto *dock = docks->findDockWidget("cad.python");
    ASSERT_TRUE(dock && dock->isFloating() && dock->isVisible());
    EXPECT_NE(dock->window(), native->window());
    auto *prompt = dock->findChild<QPlainTextEdit *>("pythonPrompt");
    auto *output = dock->findChild<QPlainTextEdit *>("pythonOutput");
    auto *editor = dock->findChild<QPlainTextEdit *>("pythonEditor");
    auto *run = dock->findChild<QPushButton *>("pythonRun");
    auto *clear = dock->findChild<QPushButton *>("pythonClear");
    auto *reset = dock->findChild<QPushButton *>("pythonReset");
    ASSERT_TRUE(prompt && output && editor && run && clear && reset);
    EXPECT_TRUE(output->isReadOnly());
    auto &session = window.current()->session;
    const auto initial = session.model();
    // 把源码填入提示框并模拟回车提交。
    // 参数 source 为要输入的 Python 源码。
    auto line = [&](const QString &source)
    {
        prompt->setPlainText(source);
        QTest::keyClick(prompt, Qt::Key_Return);
    };
    line("r = 4");
    line("r * 2");
    EXPECT_TRUE(output->toPlainText().endsWith("\n8"));
    prompt->setPlainText("r + ");
    QTest::keyClick(prompt, Qt::Key_Up);
    EXPECT_EQ(prompt->toPlainText(), "r * 2");
    QTest::keyClick(prompt, Qt::Key_Down);
    EXPECT_EQ(prompt->toPlainText(), "r + ");
    QTest::keyClick(prompt, Qt::Key_Escape);
    EXPECT_TRUE(prompt->toPlainText().isEmpty());
    const QString block =
        "for x in (10, 30, 50):\n    cad.draw.circle((x, 10), r)\nprint('已绘制', len(cad.context.active_document.model_space), '个圆')";
    dropText(prompt, QString(block).replace("\n", "\r\n"));
    EXPECT_EQ(editor->toPlainText(), block);
    EXPECT_TRUE(prompt->toPlainText().isEmpty());
    EXPECT_FALSE(session.modified());
    QTest::keyClick(editor, Qt::Key_Return, Qt::ControlModifier);
    ASSERT_EQ(session.model().entities.size(), 3u);
    EXPECT_TRUE(output->toPlainText().endsWith("已绘制 3 个圆"));
    QApplication::processEvents();
    EXPECT_TRUE(dock->window()->grab().save("python-console.png"));
    window.current()->execute("UNDO");
    EXPECT_EQ(firstDifference(initial, session.model()), "");
    dropText(prompt, "print('仅选区')\nprint(42)");
    EXPECT_TRUE(editor->toPlainText().startsWith(block));
    EXPECT_TRUE(editor->textCursor().hasSelection());
    EXPECT_EQ(run->text(), "运行选区");
    QTest::mouseClick(run, Qt::LeftButton);
    EXPECT_TRUE(output->toPlainText().endsWith("仅选区\n42"));
    EXPECT_FALSE(session.modified());
    editor->setPlainText("cad.draw.line((0,0), (5,5))\n1 / 0");
    run->click();
    EXPECT_TRUE(output->toPlainText().contains("ZeroDivisionError"));
    EXPECT_TRUE(output->toPlainText().contains("line 2"));
    clear->click();
    dropText(prompt, "print('出错前', end='')\nraise ValueError('请检查参数')");
    run->click();
    EXPECT_TRUE(output->toPlainText().contains("出错前\nTraceback"));
    EXPECT_TRUE(output->toPlainText().contains("line 4"));
    EXPECT_EQ(firstDifference(initial, session.model()), "");
    clear->click();
    EXPECT_TRUE(output->toPlainText().isEmpty());
    line("r");
    EXPECT_TRUE(output->toPlainText().endsWith("\n4"));
    reset->click();
    line("r");
    EXPECT_TRUE(output->toPlainText().contains("NameError"));
    EXPECT_EQ(cadInput->text(), "MOVE 4,");
    EXPECT_EQ(history->toPlainText(), before);
    EXPECT_FALSE(session.modified());
}

/// 验证局部粘贴和选定脚本文件均在同一图纸中运行。
TEST(PythonHost, ConsolePastesPartAndRunsExistingFilesOnTheSameDrawing)
{
    Workspace window;
    auto *docks = testDocks(window);
    window.addDrawing();
    window.show();
    window.findChild<QAction *>("action.pythonConsole")->trigger();
    QApplication::processEvents();
    auto *dock = docks->findDockWidget("cad.python");
    ASSERT_TRUE(dock);
    auto *editor = dock->findChild<QPlainTextEdit *>("pythonEditor");
    auto *output = dock->findChild<QPlainTextEdit *>("pythonOutput");
    auto *history = docks->findDockWidget("cad.console")->findChild<QPlainTextEdit *>();
    ASSERT_TRUE(editor && output && history);
    const auto messages = history->toPlainText();
    auto &session = window.current()->session;
    const auto initial = session.model();
    const QString part = R"PY(import cad

doc = cad.context.active_document

with doc.transaction("绘制零件"):
    doc.layers.ensure("零件")
    cad.draw.line((0, 0), (100, 0), layer="零件")
    cad.draw.circle((50, 30), 15, layer="零件")

cad.ops.execute("ZOOM_EXTENTS")
)PY";
    dropText(editor, part);
    EXPECT_FALSE(session.modified());
    QTest::keyClick(editor, Qt::Key_Return, Qt::ControlModifier);
    ASSERT_EQ(session.model().entities.size(), 2u) << output->toPlainText().toStdString();
    for (const auto &entry : session.model().entities)
        EXPECT_EQ(entry.second.layer, L"零件");
    const auto root = QString::fromWCharArray(AGENTCAD_TEST_SCRIPT_ROOT);
    static_cast<PythonConsole *>(dock->widget())->runFile(root + "/examples/inspect_current.py");
    EXPECT_TRUE(output->toPlainText().contains("模型空间"));
    EXPECT_TRUE(output->toPlainText().contains("'CIRCLE': 1"));
    EXPECT_EQ(history->toPlainText(), messages);
    EXPECT_EQ(editor->toPlainText(), part);
    EXPECT_EQ(window.scripts.console(*window.current(), "len(doc.model_space)", false), "2\n");
    QTemporaryDir temp(QDir::currentPath() + "/console-XXXXXX");
    ASSERT_TRUE(temp.isValid());
    const auto file = temp.filePath("控制台绘制零件.agcad").toStdWString();
    session.saveCopy(file);
    EXPECT_EQ(firstDifference(session.model(), occt::Document::open(file)->snapshot()), "");
    temp.setAutoRemove(false);
    window.current()->execute("UNDO");
    EXPECT_EQ(firstDifference(initial, session.model()), "");
    EXPECT_FALSE(session.modified());
}

/// 验证每张图纸保有独立控制台草稿，配置只恢复面板布局。
TEST(PythonHost, ConsoleKeepsDraftsPerTabUntilDrawingClosesAndRestoresOnlyLayout)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const auto path = dir.filePath("ui.ini");
    {
        Workspace window;
        auto *docks = testDocks(window);
        window.loadPreferences(path);
        window.show();
        auto *open = window.findChild<QAction *>("action.pythonConsole");
        ASSERT_TRUE(open);
        open->trigger();
        auto *dock = docks->findDockWidget("cad.python");
        ASSERT_TRUE(dock);
        auto *stack = static_cast<PythonConsole *>(dock->widget());
        EXPECT_EQ(stack->count(), 1);
        window.addDrawing();
        QApplication::processEvents();
        QPointer<QPlainTextEdit> first = stack->currentWidget()->findChild<QPlainTextEdit *>("pythonEditor");
        auto *prompt = stack->currentWidget()->findChild<QPlainTextEdit *>("pythonPrompt");
        ASSERT_TRUE(first && prompt);
        prompt->setPlainText("n = 31");
        QTest::keyClick(prompt, Qt::Key_Return);
        prompt->setPlainText("for i in range(n):");
        QTest::keyClick(prompt, Qt::Key_Return, Qt::ShiftModifier);
        first->moveCursor(QTextCursor::End);
        QTest::keyClick(first, Qt::Key_Return);
        const QString draft = "for i in range(n):\n    ";
        EXPECT_EQ(first->toPlainText(), draft);
        prompt->setPlainText("n + 1");
        dock->toggleView(false);
        EXPECT_TRUE(dock->isClosed());
        open->trigger();
        EXPECT_FALSE(dock->isClosed());
        EXPECT_EQ(first->toPlainText(), draft);
        window.addDrawing();
        auto *other = stack->currentWidget()->findChild<QPlainTextEdit *>("pythonEditor");
        ASSERT_TRUE(other && other != first && other->toPlainText().isEmpty());
        auto *tabs = window.findChild<QTabWidget *>("documents");
        ASSERT_TRUE(tabs);
        tabs->setCurrentIndex(0);
        EXPECT_EQ(stack->currentWidget()->findChild<QPlainTextEdit *>("pythonEditor"), first.data());
        EXPECT_EQ(first->toPlainText(), draft);
        EXPECT_EQ(prompt->toPlainText(), "n + 1");
        QTest::keyClick(prompt, Qt::Key_Return);
        EXPECT_TRUE(stack->currentWidget()->findChild<QPlainTextEdit *>("pythonOutput")->toPlainText().endsWith("\n32"));
        window.findChild<QAction *>("action.close")->trigger();
        EXPECT_TRUE(first.isNull());
        EXPECT_EQ(stack->count(), 2);
        other->setPlainText("secret_draft = 42");
        EXPECT_TRUE(window.close());
    }
    {
        Workspace window;
        auto *docks = testDocks(window);
        window.loadPreferences(path);
        window.addDrawing();
        window.show();
        QApplication::processEvents();
        auto *dock = docks->findDockWidget("cad.python");
        ASSERT_TRUE(dock && dock->isFloating() && dock->isVisible());
        auto *editor = dock->findChild<QPlainTextEdit *>("pythonEditor");
        ASSERT_TRUE(editor && editor->toPlainText().isEmpty());
        window.findChild<QAction *>("resetLayout")->trigger();
        window.findChild<QAction *>("action.pythonConsole")->trigger();
        QApplication::processEvents();
        EXPECT_TRUE(dock->isFloating() && dock->isVisible());
        EXPECT_NE(dock->window(), docks->findDockWidget("cad.console")->window());
    }
}

/// 验证脚本制图和桌面操作共享实时模型及撤销边界。
TEST(PythonHost, DraftingCommandsShareTheLiveDatabaseAndUndoBoundary)
{
    Workspace window;
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.resize(1440, 850);
    window.addDrawing();
    window.show();
    QApplication::processEvents();
    auto *page = window.current();
    auto &s = page->session;
    auto &scripts = window.scripts;
    const auto original = s.model();
    QTemporaryDir dir(QDir::currentPath() + "/drafting-XXXXXX");
    ASSERT_TRUE(dir.isValid());
    // 将 Python 源码写入临时脚本并通过脚本入口执行。
    // 参数 code 为待写入脚本的源码字节。
    auto run = [&](QByteArray code)
    {
        QFile file(dir.filePath("draft.py"));
        if (!file.open(QIODevice::WriteOnly) || file.write(code) != code.size())
            throw std::runtime_error("Cannot write test script");
        file.close();
        return scripts.execute(*page, "script", file.fileName());
    };
    const auto root = QString::fromWCharArray(AGENTCAD_TEST_SCRIPT_ROOT);
    ASSERT_NO_THROW(scripts.execute(*page, "script", root + "/examples/drafting_tools.py"));
    ASSERT_EQ(s.model().entities.size(), 16u);
    EXPECT_TRUE(window.grab().save("drafting-python.png"));
    const auto file = dir.filePath("长圆孔安装板.agcad").toStdWString();
    s.saveCopy(file);
    EXPECT_EQ(firstDifference(s.model(), occt::Document::open(file)->snapshot()), "");
    dir.setAutoRemove(false);
    page->execute("UNDO");
    EXPECT_EQ(firstDifference(s.model(), original), "");
    ASSERT_NO_THROW(run(R"PY(import cad
do = cad.ops.execute
assert cad.snap.nearest((50,0), tolerance=0.1) is None
plate = do("RECTANG", first=(0,0), opposite=(100,60)).entity
assert plate.closed and plate.type == "POLYLINE" and len(plate.points) == 4 and not plate.bulges
assert plate.points3d[1] == (100,0,0)
hit = cad.snap.nearest((50,0.02), tolerance=0.1)
assert hit.kind == "midpoint" and hit.point == (50,0)
assert cad.snap.orthogonal((10,11),(20,13)) == (20,11)
arc = do("ARC", start=(5,0), through=(0,5), end=(-5,0)).entity
assert arc.type == "ARC" and arc.planar and abs(arc.sweep_angle-180)<1e-8
assert abs(arc.start[0]-5)<1e-9 and abs(arc.end[0]+5)<1e-9
path = do("PLINE", points=[(1,1),(10,2),(30,7)], closed=True).entity
copies = do("COPY", entities=[path,path,arc], delta=(12,3))
assert copies.changed_count == 2 and copies.entity.points[0] == (13,4)
assert do("ROTATE", entities=copies.entities, base=(0,0), angle=90).changed_count == 2
assert abs(copies.entity.points[0][0]+4)<1e-8
assert do("OFFSET", entities=[arc], distance=-1).entity.radius == 4
a = cad.draw.line((0,10),(100,10))
b = cad.draw.line((20,0),(20,20))
c = cad.draw.line((70,0),(70,20))
assert cad.snap.nearest((20,10),0.01).kind == "intersection"
kept = do("TRIM", target=a, cutters=[b,c], pick=(40,10))
assert kept.changed_count == 2 and kept.entity.id == a.id
assert abs(a.end[0]-20)<1e-8 and abs(kept.entities[1].start[0]-70)<1e-8
assert cad.snap.nearest((50,10),0.01) is None
)PY"));
    page->execute("UNDO");
    EXPECT_EQ(firstDifference(s.model(), original), "");
    EXPECT_THROW(run(R"PY(import cad
p = cad.draw.rectangle((0,0),(20,10))
try:
    cad.ops.execute("TRIM",target=p,cutters=[p],pick=(5,0))
except Exception:
    pass
)PY"),
                 std::runtime_error);
    EXPECT_THROW(run(R"PY(import cad
cad.draw.polyline([(0,0),(1,1)])
try:
    cad.draw.arc((0,0),(1,1),(2,2))
except ValueError:
    pass
)PY"),
                 std::runtime_error);
    EXPECT_EQ(firstDifference(s.model(), original), "");
    EXPECT_FALSE(s.modified());
}

/// 验证脚本及其插件在当前实际图纸会话中执行。
TEST(PythonHost, RunsScriptsAndPluginsOnTheLiveDocument)
{
    Workspace window;
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.addDrawing();
    window.show();
    QApplication::processEvents();
    auto &scripts = window.scripts;
    auto *page = window.current();
    auto &session = page->session;
    const auto original = session.model();
    const auto root = QString::fromWCharArray(AGENTCAD_TEST_SCRIPT_ROOT);
    const auto plate = root + "/plugins/plate/plugin.json";
    const auto holes = root + "/plugins/holes/plugin.json";
    QTemporaryDir temp;
    ASSERT_TRUE(temp.isValid());
    // 在测试目录中写入脚本文件并返回完整路径。
    // 参数 name 为临时文件名，data 为要写入的源码字节。
    auto write = [&](QString name, QByteArray data)
    {
        QFile file(temp.filePath(name));
        if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size())
            throw std::runtime_error("Cannot write test script");
        return file.fileName();
    };
    // 写入带中文文件名的临时脚本，然后交给脚本控制器运行。
    // 参数 code 为待执行的 Python 源码。
    auto run = [&](QByteArray code) { return scripts.execute(*page, "script", write("验证脚本.py", code)); };
    scripts.manage("load", plate);
    ASSERT_TRUE(scripts.registered("plate"));
    scripts.manage("load", holes);
    EXPECT_THROW(scripts.manage("load", plate), std::runtime_error);
    auto *input = window.findChild<QLineEdit *>("command");
    ASSERT_NE(input, nullptr);
    // 从 CAD 命令行提交文本并处理待分发的界面事件。
    // 参数 line 为命令文本。
    auto enter = [&](const QString &line)
    {
        input->setText(line);
        QTest::keyClick(input, Qt::Key_Return);
        QApplication::processEvents();
    };
    enter("PLATE");
    ASSERT_EQ(session.model().entities.size(), 16u);
    int lines = 0, circles = 0;
    for (const auto &[id, item] : session.model().entities)
    {
        if (std::holds_alternative<Line>(item.geometry))
            ++lines;
        if (std::holds_alternative<Circle>(item.geometry))
        {
            ++circles;
            EXPECT_EQ(item.layer, L"HOLES");
        }
    }
    EXPECT_EQ(lines, 12);
    EXPECT_EQ(circles, 4);
    // 选择与十字中心线错开的 3-4-5 圆周点，避免同时拾取两种图元。
    const auto edge = page->view.project({18, 79}) / page->devicePixelRatioF();
    QTest::mouseClick(page, Qt::LeftButton, Qt::NoModifier, edge.toPoint());
    ASSERT_EQ(session.selection().size(), 1u);
    ASSERT_TRUE(window.grab().save("python-workspace.png"));
    QTemporaryDir output(QDir::currentPath() + "/python-plate-XXXXXX");
    ASSERT_TRUE(output.isValid());
    auto drawing = output.filePath("Python四孔板.agcad");
    session.saveCopy(drawing.toStdWString());
    auto reopened = occt::Document::open(drawing.toStdWString());
    EXPECT_EQ(firstDifference(session.model(), reopened->snapshot()), "");
    reopened.reset();
    output.setAutoRemove(false);
    enter("UNDO");
    EXPECT_EQ(firstDifference(original, session.model()), "");
    EXPECT_FALSE(session.modified());

    scripts.manage("disable", "agentcad.plate");
    EXPECT_FALSE(scripts.registered("PLATE"));
    EXPECT_TRUE(scripts.registered("MOVE_HOLES"));
    scripts.manage("load", plate);
    EXPECT_TRUE(scripts.registered("PLATE"));
    auto broken = write("plugin.json", R"({"id":"broken","version":"1","name":"故障插件","entry":"broken.py","api_version":1})");
    write("broken.py", "import cad\n@cad.command('PARTIAL')\ndef partial(): pass\nraise RuntimeError('broken')\n");
    EXPECT_THROW(scripts.manage("load", broken), std::runtime_error);
    EXPECT_FALSE(scripts.registered("PARTIAL"));
    EXPECT_TRUE(scripts.registered("PLATE"));
    EXPECT_EQ(scripts.plugins().size(), 2u);
    write("broken.py", "import cad\n@cad.command('LINE')\ndef override(): pass\n");
    EXPECT_THROW(scripts.manage("load", broken), std::runtime_error);
    EXPECT_FALSE(scripts.registered("LINE"));
    write("broken.py", "import cad\n@cad.command('TRIM')\ndef override(): pass\n");
    EXPECT_THROW(scripts.manage("load", broken), std::runtime_error);
    EXPECT_FALSE(scripts.registered("TRIM"));
    ASSERT_TRUE(QDir(temp.path()).mkdir("sub"));
    auto outside = write("sub/plugin.json", R"({"id":"escape","version":"1","name":"越界","entry":"../outside.py","api_version":1})");
    write("outside.py", "import cad\n@cad.command('OUTSIDE')\ndef outside(): pass\n");
    EXPECT_THROW(scripts.manage("load", outside), std::runtime_error);
    EXPECT_FALSE(scripts.registered("OUTSIDE"));
    EXPECT_TRUE(scripts.registered("PLATE"));
    EXPECT_THROW(run("import cad\ncad.draw.line((0,0),(1,1))\nraise ValueError('cancel')"), std::runtime_error);
    EXPECT_THROW(run("import cad\ncad.draw.circle((0,0),2)\ntry: cad.draw.circle((1,1),False)\nexcept ValueError: pass"), std::runtime_error);
    EXPECT_EQ(firstDifference(original, session.model()), "");
    EXPECT_FALSE(session.modified());
    const auto log = run(R"PY(import cad
doc = cad.context.active_document
a = cad.draw.line((0,0),(2,0))
cad.retained = a
assert a.end == (2,0)
b = cad.draw.circle((10,5),4)
c = cad.ops.execute("CIRCLE",center=(20,5),radius=3).entity
assert doc.entity(b.id).radius == 4 and c.center == (20,5)
print(len(doc.model_space))
)PY");
    EXPECT_EQ(log, "3");
    EXPECT_TRUE(scripts.execute(*page, "script", root + "/examples/inspect_current.py").contains("CIRCLE"));
    EXPECT_THROW(run("import cad\ncad.ops.execute('UNDO')"), std::runtime_error);
    EXPECT_THROW(run("import cad\nprint(cad.retained.layer)"), std::runtime_error);
    std::vector<Handle> ids;
    for (const auto &entry : session.model().entities)
        ids.push_back(entry.first);
    session.select(ids, false, false);
    const auto before = session.model();
    enter("MOVE_HOLES");
    for (const auto &[id, item] : session.model().entities)
        EXPECT_EQ(item.layer, std::holds_alternative<Circle>(item.geometry) ? L"HOLES" : L"0");
    enter("MOVE_HOLES");
    enter("UNDO");
    EXPECT_EQ(firstDifference(before, session.model()), "");
    enter("UNDO");
    EXPECT_EQ(firstDifference(original, session.model()), "");

    run(R"PY(import cad
doc = cad.context.active_document
assert not doc.has_working_file and not doc.path
layer = doc.layers.ensure("加工孔")
line = cad.draw.line((0,0),(1,2))
line.start, line.end = (12, 20), (15, 22)
assert line.start == (12, 20) and line.end == (15, 22)
a = cad.draw.circle((0,0),2)
a.center, a.radius = (50, 30), 4
b = cad.draw.circle((10,10),3,layer=layer.name)
assert doc.entity(a.id).center == (50, 30) and a.radius == 4
assert layer.visible and not layer.frozen and not layer.locked
layer.visible = False
assert not layer.visible
assert cad.ops.execute("LAYON", layer=layer.name).changed_count == 1
layer.locked = True
assert layer.locked and layer.visible
cad.stale_layer = layer
)PY");
    const auto locked = session.model();
    EXPECT_TRUE(locked.layers.at(L"加工孔").locked);
    EXPECT_THROW(run("import cad\nprint(cad.stale_layer.locked)"), std::runtime_error);
    EXPECT_THROW(run(R"PY(import cad
line,a,b = cad.context.active_document.model_space
line.end = (7, 9)
try:
    b.radius = 5
except ValueError:
    pass
)PY"),
                 std::runtime_error);
    EXPECT_EQ(firstDifference(locked, session.model()), "");
    EXPECT_THROW(run("import cad\ncad.context.active_document.model_space[0].center = (2,3)"), std::runtime_error);
    EXPECT_THROW(run("import cad\ncad.context.active_document.model_space[0].start = (2,3,5)"), std::runtime_error);
    EXPECT_THROW(run("import cad\ncad.context.active_document.model_space[1].radius = False"), std::runtime_error);
    ids.clear();
    for (const auto &entry : locked.entities)
        ids.push_back(entry.first);
    session.select(ids, false, false);
    // 针对当前图纸执行示例目录中的改孔脚本。
    auto resize = [&] { return scripts.execute(*page, "script", root + "/examples/resize_holes.py"); };
    EXPECT_THROW(resize(), std::runtime_error);
    EXPECT_EQ(firstDifference(locked, session.model()), "");
    run("import cad\ncad.context.active_document.layers.get('加工孔').locked = False");
    const auto unlocked = session.model();
    EXPECT_TRUE(resize().contains("实际修改 2 个"));
    EXPECT_TRUE(resize().contains("实际修改 0 个"));
    auto working = temp.filePath("孔径校验.agcad");
    session.saveAs(working.toStdWString());
    EXPECT_EQ(run("import cad\ndoc = cad.context.active_document\nassert doc.has_working_file\nprint(doc.path)"), working);
    EXPECT_EQ(firstDifference(session.model(), occt::Document::open(working.toStdWString())->snapshot()), "");
    enter("UNDO");
    EXPECT_EQ(firstDifference(unlocked, session.model()), "");
    EXPECT_TRUE(session.modified());
    enter("REDO");
    EXPECT_FALSE(session.modified());
}
} // namespace agentcad
