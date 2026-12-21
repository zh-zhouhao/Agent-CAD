#include "ui/theme.h"
#include "workspace/profile.h"
#include "workspace/workspace.h"
#include <DockAreaWidget.h>
#include <DockManager.h>
#include <DockWidget.h>
#include <FloatingDockContainer.h>
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QProcess>
#include <QPushButton>
#include <QSettings>
#include <QTabWidget>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QToolBar>
#include <cstdio>
#include <gtest/gtest.h>

namespace pythonoda
{
TEST(DesktopStartup, PreservesExistingWorkspaceAndRecoveryAcrossRename)
{
    QTemporaryDir root;
    ASSERT_TRUE(root.isValid());
    EXPECT_EQ(QApplication::applicationName(), QStringLiteral("Agent-CAD"));
    const QDir current(root.filePath(CAD_PRODUCT_NAME));
    const QDir previous(root.filePath(legacyProfileNames[0]));
    const QDir legacy(root.filePath(legacyProfileNames[1]));
    EXPECT_EQ(workspaceProfile(current.path()).path(), current.path());
    ASSERT_TRUE(legacy.mkpath("recovery/drawing"));
    EXPECT_EQ(workspaceProfile(current.path()).path(), legacy.path());
    ASSERT_TRUE(legacy.rmdir("recovery/drawing"));
    ASSERT_TRUE(QFile(legacy.filePath("workspace.ini")).open(QIODevice::WriteOnly));
    EXPECT_EQ(workspaceProfile(current.path()).path(), legacy.path());
    // 新目录只有空壳时仍须找到恢复图。两个旧版本同时存在时按版本优先，不混用配置。
    ASSERT_TRUE(current.mkpath("."));
    ASSERT_TRUE(previous.mkpath("recovery/drawing"));
    EXPECT_EQ(workspaceProfile(current.path()).path(), previous.path());
    ASSERT_TRUE(previous.rmdir("recovery/drawing"));
    ASSERT_TRUE(QFile(previous.filePath("workspace.ini")).open(QIODevice::WriteOnly));
    EXPECT_EQ(workspaceProfile(current.path()).path(), previous.path());
    ASSERT_TRUE(QFile(current.filePath("workspace.ini")).open(QIODevice::WriteOnly));
    EXPECT_EQ(workspaceProfile(current.path()).path(), current.path());
}

TEST(Workspace, DraftingSolidMenusAndPlanarTools)
{
    oda::Runtime runtime;
    Workspace window(runtime);
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.resize(1450, 920);
    window.addDrawing();
    window.show();
    QApplication::processEvents();
    auto *page = window.current();
    ASSERT_TRUE(page && page->ready());
    auto item = [&](const char *id) { return window.findChild<QAction *>(QString("action.") + id); };
    ASSERT_TRUE(item("box") && item("iso") && item("subtract") && item("extrude"));
    EXPECT_FALSE(item("extrude")->isEnabled());
    QTimer::singleShot(0,
                       [&]
                       {
                           if (auto *form = page->findChild<QDialog *>("primitiveForm"))
                               form->accept();
                       });
    item("box")->trigger();
    ASSERT_EQ(page->session.model().entities.size(), 1u);
    EXPECT_FALSE(page->topView());
    ASSERT_EQ(page->session.selection().size(), 1u);
    auto box = *page->session.selection().begin();
    const auto revision = page->session.revision();
    QTest::mouseClick(page, Qt::LeftButton, Qt::NoModifier, QPoint(page->width() - 72, 39));
    EXPECT_TRUE(page->topView());
    QTest::mouseClick(page, Qt::LeftButton, Qt::NoModifier, QPoint(page->width() - 97, 132));
    EXPECT_FALSE(page->topView());
    EXPECT_EQ(page->session.revision(), revision);
    EXPECT_EQ(page->session.selection().count(box), 1u);
    page->execute("CYLINDER 20,15,-1 5 12");
    ASSERT_EQ(page->session.selection().size(), 1u);
    auto cylinder = *page->session.selection().begin();
    page->session.select({box, cylinder}, false, false);
    page->changed();
    EXPECT_TRUE(item("subtract")->isEnabled());
    ASSERT_TRUE(item("interfere") && item("interfere")->isEnabled());
    const auto beforeCheck = page->session.revision();
    item("interfere")->trigger();
    EXPECT_EQ(page->session.revision(), beforeCheck);
    EXPECT_EQ(page->session.selection().size(), 2u);
    QTimer::singleShot(0,
                       [&]
                       {
                           if (auto *form = page->findChild<QDialog *>("booleanForm"))
                           {
                               auto *target = form->findChild<QComboBox *>("booleanTarget");
                               if (target)
                                   target->setCurrentIndex(target->findData(QString::fromStdString(formatHandle(box))));
                               form->accept();
                           }
                       });
    item("subtract")->trigger();
    EXPECT_EQ(page->session.model().entities.size(), 1u);
    EXPECT_TRUE(page->session.model().entities.count(box));
    page->execute("VRIGHT");
    ASSERT_TRUE(page->ready());
    page->activate(Canvas::Tool::Circle);
    EXPECT_TRUE(page->topView());
    page->execute("UNDO");
    EXPECT_EQ(page->session.model().entities.size(), 2u);
}

TEST(Workspace, KeepsToolbarInSyncWithCommandsAndDocumentSwitches)
{
    oda::Runtime runtime;
    Workspace window(runtime);
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.resize(920, 620);
    auto item = [&](const char *id) { return window.findChild<QAction *>(QString("action.") + id); };
    auto *bar = window.findChild<QToolBar *>("cadTools");
    auto *combo = window.findChild<QComboBox *>("currentLayer");
    auto *layers = window.findChild<QListWidget *>("layers");
    ASSERT_TRUE(bar && combo && layers);
    auto *brand = window.findChild<QLabel *>("brand");
    ASSERT_TRUE(brand);
    EXPECT_EQ(brand->text(), QStringLiteral("Agent-CAD"));
    EXPECT_TRUE(window.windowTitle().contains(brand->text()));
    for (auto id : {"select", "line", "circle", "save", "undo", "redo", "move", "erase", "run"})
    {
        auto *action = item(id);
        ASSERT_TRUE(action);
        EXPECT_TRUE(bar->actions().contains(action));
        EXPECT_FALSE(action->icon().isNull());
        EXPECT_FALSE(action->isEnabled());
    }
    // 插件管理无需活动文档；运行脚本则必须绑定当前图纸。
    auto *menu = window.findChild<QMenu *>("pythonMenu");
    ASSERT_TRUE(menu && item("plugins"));
    EXPECT_TRUE(menu->actions().contains(item("run")));
    EXPECT_TRUE(menu->actions().contains(item("plugins")));
    EXPECT_TRUE(bar->actions().contains(item("plugins")));
    EXPECT_TRUE(item("plugins")->isEnabled());
    EXPECT_EQ(item("run")->shortcut(), QKeySequence("Ctrl+Shift+R"));
    window.addDrawing();
    window.show();
    QApplication::processEvents();
    auto *page = window.current();
    ASSERT_TRUE(page && page->ready());
    EXPECT_TRUE(item("run")->isEnabled());
    EXPECT_TRUE(item("select")->isChecked());
    EXPECT_TRUE(item("save")->isEnabled());
    EXPECT_FALSE(item("undo")->isEnabled());
    item("line")->trigger();
    EXPECT_EQ(page->tool(), Canvas::Tool::Line);
    EXPECT_TRUE(item("line")->isChecked());
    QTest::keyClick(page, Qt::Key_Escape);
    EXPECT_TRUE(item("select")->isChecked());
    page->execute("CIRCLE");
    EXPECT_TRUE(item("circle")->isChecked());
    page->execute("LAYER 轮廓");
    page->execute("CIRCLE 10,10 4");
    page->execute("ZOOM_EXTENTS");
    EXPECT_TRUE(item("select")->isChecked());
    EXPECT_EQ(combo->currentText(), "轮廓");
    const int zero = combo->findText("0");
    ASSERT_GE(zero, 0);
    combo->activated(zero);
    EXPECT_EQ(page->session.layer(), L"0");
    layers->setCurrentRow(combo->findText("轮廓"));
    EXPECT_EQ(combo->currentText(), "轮廓");
    EXPECT_TRUE(item("undo")->isEnabled());
    item("undo")->trigger();
    EXPECT_TRUE(item("redo")->isEnabled());
    item("redo")->trigger();
    EXPECT_FALSE(item("redo")->isEnabled());
    window.addDrawing();
    EXPECT_FALSE(item("undo")->isEnabled());
    EXPECT_EQ(combo->currentText(), "0");
    EXPECT_FALSE(item("move")->isEnabled());
    QApplication::processEvents();
    EXPECT_GE(window.current()->height(), 250);
    EXPECT_GE(window.current()->width(), 500);
    EXPECT_EQ(bar->toolButtonStyle(), Qt::ToolButtonIconOnly);
    EXPECT_TRUE(combo->isVisible());
    for (auto id : {"open", "save", "line", "circle", "extents"})
        EXPECT_TRUE(bar->widgetForAction(item(id))->isVisible());
    ASSERT_TRUE(window.grab().save("compact.png"));
    auto *grid = item("grid");
    ASSERT_TRUE(grid && grid->isChecked());
    const auto withGrid = window.current()->grab().toImage();
    grid->trigger();
    EXPECT_FALSE(grid->isChecked());
    EXPECT_FALSE(window.current()->session.modified());
    EXPECT_NE(window.current()->grab().toImage(), withGrid);
    window.resize(1350, 820);
    QApplication::processEvents();
    EXPECT_EQ(bar->toolButtonStyle(), Qt::ToolButtonTextUnderIcon);
    EXPECT_TRUE(combo->isVisible());
    EXPECT_TRUE(bar->widgetForAction(item("help"))->isVisible());
    auto *tabs = window.findChild<QTabWidget *>("documents");
    tabs->setCurrentIndex(0);
    EXPECT_TRUE(item("undo")->isEnabled());
    EXPECT_EQ(page, window.current());
    EXPECT_EQ(combo->currentText(), "轮廓");
}

TEST(Workspace, RestoresDockTabsAndRecoversFromInvalidLayout)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const auto prefs = dir.filePath("ui.ini");
    oda::Runtime runtime;
    {
        Workspace window(runtime, dir.path());
        window.setAttribute(Qt::WA_DontShowOnScreen);
        window.loadPreferences(prefs);
        window.addDrawing();
        window.show();
        QApplication::processEvents();
        auto *manager = qobject_cast<ads::CDockManager *>(window.centralWidget());
        ASSERT_TRUE(manager);
        ASSERT_EQ(manager->dockWidgetsMap().size(), 4);
        ASSERT_TRUE(manager->centralWidget());
        EXPECT_FALSE(manager->centralWidget()->features().testFlag(ads::CDockWidget::DockWidgetClosable));
        auto *layers = manager->findDockWidget("cad.layers");
        auto *properties = manager->findDockWidget("cad.properties");
        auto *console = manager->findDockWidget("cad.console");
        ASSERT_TRUE(layers && properties && console);
        QObject::connect(manager, &ads::CDockManager::floatingWidgetCreated,
                         [](ads::CFloatingDockContainer *container) { container->setAttribute(Qt::WA_DontShowOnScreen); });
        properties->setFloating();
        QApplication::processEvents();
        EXPECT_TRUE(properties->isFloating());
        manager->addDockWidgetTabToArea(properties, layers->dockAreaWidget());
        EXPECT_FALSE(properties->isFloating());
        EXPECT_EQ(layers->dockAreaWidget(), properties->dockAreaWidget());
        console->toggleViewAction()->trigger();
        ASSERT_TRUE(console->isClosed());
        QTest::keyClicks(window.current(), "l");
        EXPECT_FALSE(console->isClosed());
        EXPECT_EQ(window.findChild<QLineEdit *>("command")->text(), "l");
        console->toggleView(false);
        EXPECT_TRUE(window.close());
    }
    {
        Workspace window(runtime, dir.path());
        window.setAttribute(Qt::WA_DontShowOnScreen);
        window.loadPreferences(prefs);
        window.addDrawing();
        window.show();
        QApplication::processEvents();
        auto *manager = qobject_cast<ads::CDockManager *>(window.centralWidget());
        ASSERT_TRUE(manager);
        auto *layers = manager->findDockWidget("cad.layers");
        auto *properties = manager->findDockWidget("cad.properties");
        auto *console = manager->findDockWidget("cad.console");
        ASSERT_TRUE(layers && properties && console);
        EXPECT_EQ(layers->dockAreaWidget(), properties->dockAreaWidget());
        EXPECT_TRUE(console->isClosed());
        auto *reset = window.findChild<QAction *>("resetLayout");
        ASSERT_TRUE(reset);
        window.current()->execute("LINE 0,0 10,10");
        reset->trigger();
        QApplication::processEvents();
        EXPECT_FALSE(console->isClosed());
        EXPECT_NE(layers->dockAreaWidget(), properties->dockAreaWidget());
        EXPECT_TRUE(window.current()->session.modified());
        EXPECT_EQ(window.current()->session.model().entities.size(), 1u);
        EXPECT_TRUE(window.current()->ready());
    }
    QSettings(prefs, QSettings::IniFormat).setValue("dockLayout", QByteArray("<?xml invalid"));
    Workspace recovered(runtime, dir.path());
    recovered.setAttribute(Qt::WA_DontShowOnScreen);
    recovered.loadPreferences(prefs);
    recovered.addDrawing();
    recovered.show();
    QApplication::processEvents();
    auto *manager = qobject_cast<ads::CDockManager *>(recovered.centralWidget());
    ASSERT_TRUE(manager);
    for (auto *panel : manager->dockWidgetsMap())
        EXPECT_FALSE(panel->isClosed());
    EXPECT_TRUE(recovered.current()->ready());
}

TEST(Workspace, ExercisesCommandInputSelectionCopyAndDocumentSwitch)
{
    oda::Runtime runtime;
    Workspace window(runtime);
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.addDrawing();
    window.show();
    QApplication::processEvents();
    auto *page = window.current();
    ASSERT_TRUE(page && page->ready());
    auto *input = window.findChild<QLineEdit *>("command");
    ASSERT_NE(input, nullptr);
    auto enter = [&](QString text)
    {
        input->setText(text);
        QTest::keyClick(input, Qt::Key_Return);
        QApplication::processEvents();
    };
    enter("LAYER 轮廓");
    enter("LINE 0,0 120,0");
    enter("LINE 120,0 120,80");
    enter("LINE 120,80 0,80");
    enter("LINE 0,80 0,0");
    enter("LAYER 安装孔");
    for (auto center : {"15,15", "15,65", "105,15", "105,65"})
        enter(QString("CIRCLE %1 5").arg(center));
    enter("ZOOM_EXTENTS");
    ASSERT_EQ(page->session.model().entities.size(), 8u);
    const auto edge = page->view.project({20, 65}) / page->devicePixelRatioF();
    QTest::mouseClick(page, Qt::LeftButton, Qt::NoModifier, edge.toPoint());
    ASSERT_EQ(page->session.selection().size(), 1u);
    const auto &item = page->session.model().entities.at(*page->session.selection().begin());
    EXPECT_EQ(item.layer, L"安装孔");
    const auto capture = window.grab();
    ASSERT_TRUE(capture.save("workspace.png"));
    // 让真实图层面板跨区停靠。随后在命令面板关闭的状态下，双击属性仍须路由到当前文档。
    auto *docks = qobject_cast<ads::CDockManager *>(window.centralWidget());
    ASSERT_TRUE(docks);
    auto *layerDock = docks->findDockWidget("cad.layers");
    auto *consoleDock = docks->findDockWidget("cad.console");
    ASSERT_TRUE(layerDock && consoleDock);
    docks->addDockWidget(ads::LeftDockWidgetArea, layerDock);
    consoleDock->toggleView(false);
    QApplication::processEvents();
    ASSERT_TRUE(consoleDock->isClosed());
    page->execute("ZOOM_EXTENTS");
    EXPECT_LT(layerDock->mapTo(&window, QPoint()).x(), page->mapTo(&window, QPoint()).x());
    ASSERT_TRUE(window.grab().save("two-sides.png"));
    auto *properties = window.findChild<QTableWidget *>("properties");
    ASSERT_NE(properties, nullptr);
    for (int i = 0; i < properties->rowCount(); ++i)
        if (properties->item(i, 0)->text() == "半径")
            properties->cellDoubleClicked(i, 1);
    EXPECT_FALSE(consoleDock->isClosed());
    EXPECT_EQ(input->text(), "RADIUS 5");
    EXPECT_EQ(input->selectedText(), "5");
    QTest::keyClicks(input, "7");
    QTest::keyClick(input, Qt::Key_Return);
    EXPECT_DOUBLE_EQ(std::get<Circle>(page->session.model().entities.at(*page->session.selection().begin()).geometry).radius, 7);
    enter("UNDO");
    QTemporaryDir output(QDir::currentPath() + "/roundtrip-XXXXXX");
    ASSERT_TRUE(output.isValid());
    const auto file = output.filePath("四孔板" CAD_FILE_EXT);
    page->session.saveCopy(file.toStdWString());
    window.addDrawing(file);
    QApplication::processEvents();
    ASSERT_TRUE(window.current()->ready());
    EXPECT_EQ(firstDifference(page->session.model(), window.current()->session.model()), "");
    EXPECT_TRUE(window.current()->session.selection().empty());
    auto *tabs = window.findChild<QTabWidget *>("documents");
    ASSERT_NE(tabs, nullptr);
    tabs->setCurrentIndex(0);
    EXPECT_EQ(window.current(), page);
    EXPECT_EQ(page->session.selection().size(), 1u);
    EXPECT_THROW(window.addDrawing(output.filePath("missing" CAD_FILE_EXT)), std::runtime_error);
    EXPECT_EQ(window.current(), page);
    output.setAutoRemove(false);
}

TEST(Workspace, SavesActiveWorkingFileAndRefreshesDirtyMark)
{
    QTemporaryDir dir;
    oda::Runtime runtime;
    Workspace window(runtime);
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.addDrawing();
    auto &page = *window.current();
    const auto file = dir.filePath("工作图" CAD_FILE_EXT);
    page.session.saveAs(file.toStdWString());
    page.execute("LINE 0,0 12,12");
    auto *tabs = window.findChild<QTabWidget *>("documents");
    ASSERT_TRUE(tabs->tabText(0).endsWith('*'));
    for (auto *action : window.findChildren<QAction *>())
        if (action->shortcut() == QKeySequence(QKeySequence::Save))
            action->trigger();
    EXPECT_FALSE(page.session.modified());
    EXPECT_FALSE(tabs->tabText(0).endsWith('*'));
    EXPECT_EQ(tabs->tabToolTip(0), file);
    EXPECT_EQ(oda::Drawing::open(runtime, file.toStdWString())->snapshot().entities.size(), 1u);
    page.execute("UNDO");
    EXPECT_TRUE(page.session.modified());
    page.execute("REDO");
    EXPECT_FALSE(page.session.modified());
}

TEST(Workspace, RecoversAfterAbruptExitAndFallsBackFromCorruptLatestDwg)
{
    QTemporaryDir root;
    ASSERT_TRUE(root.isValid());
    QProcess child;
    child.start(QCoreApplication::applicationFilePath(), {"--write-recovery-fixture", root.path()});
    QByteArray received;
    while (!received.contains("checkpoint-ready") && child.waitForReadyRead(30000))
        received += child.readAllStandardOutput();
    ASSERT_TRUE(received.contains("checkpoint-ready")) << child.readAllStandardError().constData();
    child.kill();
    ASSERT_TRUE(child.waitForFinished(15000));
    EXPECT_EQ(child.exitStatus(), QProcess::CrashExit);
    const auto pending = RecoverySlot::pending(root.path());
    ASSERT_EQ(pending.size(), 1);
    ASSERT_EQ(pending.first().generations.size(), 2);
    QFile newest(pending.first().generations.front());
    ASSERT_TRUE(newest.open(QIODevice::WriteOnly | QIODevice::Truncate));
    newest.write("broken");
    newest.close();
    oda::Runtime runtime;
    Workspace window(runtime, root.path());
    window.restore(pending.first().key);
    auto &canvas = *window.current();
    EXPECT_TRUE(canvas.session.modified());
    EXPECT_TRUE(canvas.path().isEmpty());
    EXPECT_EQ(canvas.session.model().entities.size(), 2u);
    EXPECT_TRUE(RecoverySlot::pending(root.path()).empty());
    EXPECT_THROW(window.restore(pending.first().key), std::runtime_error);
    canvas.execute("CIRCLE 10,10 2");
    canvas.execute("UNDO");
    EXPECT_TRUE(canvas.session.modified());
    canvas.session.saveAs(root.filePath("恢复结果" CAD_FILE_EXT).toStdWString());
    EXPECT_EQ(oda::Drawing::open(runtime, canvas.session.drawing().path())->snapshot().entities.size(), 2u);
    window.checkpoint();
    EXPECT_FALSE(canvas.recovery);
    EXPECT_TRUE(RecoverySlot::pending(root.path()).empty());
}

TEST(Workspace, CheckpointsOnlyNewCommittedStatesAndKeepsOtherDocumentsIndependent)
{
    QTemporaryDir root;
    oda::Runtime runtime;
    Workspace window(runtime, root.path());
    window.addDrawing();
    auto *a = window.current();
    a->session.runCommand(
        [&]
        {
            a->session.execute("LINE 0,0 5,2");
            window.checkpoint();
            EXPECT_FALSE(a->recovery);
        });
    window.addDrawing();
    window.checkpoint();
    window.checkpoint();
    ASSERT_TRUE(a->recovery);
    EXPECT_EQ(a->recovery->entry().generations.size(), 1);
    EXPECT_FALSE(window.current()->recovery);
    EXPECT_TRUE(a->session.modified());
    a->execute("UNDO");
    window.checkpoint();
    EXPECT_FALSE(a->recovery);
}

TEST(Workspace, FiltersAndTogglesSelectedLayer)
{
    oda::Runtime runtime;
    Workspace window(runtime);
    window.addDrawing();
    auto *canvas = window.current();
    auto *filter = window.findChild<QLineEdit *>("layerFilter");
    auto *layers = window.findChild<QListWidget *>("layers");
    auto *lock = window.findChild<QPushButton *>("lockLayer");
    auto *hide = window.findChild<QPushButton *>("hideLayer");
    ASSERT_TRUE(filter && layers && lock && hide);
    canvas->execute("LAYER 孔位 A");
    canvas->execute("CIRCLE 10,10 4");
    filter->setText("b");
    EXPECT_FALSE(lock->isEnabled());
    filter->setText("a");
    ASSERT_TRUE(lock->isEnabled());
    EXPECT_FALSE(layers->currentItem()->isHidden());
    lock->click();
    EXPECT_TRUE(canvas->session.model().layers.at(L"孔位 A").locked);
    hide->click();
    EXPECT_TRUE(canvas->session.model().layers.at(L"孔位 A").off);
    hide->click();
    lock->click();
    EXPECT_FALSE(canvas->session.model().layers.at(L"孔位 A").locked);
    EXPECT_FALSE(canvas->session.model().layers.at(L"孔位 A").off);
}

TEST(Workspace, SnapsExactCoordinatesCombinesKeyboardWithMouseAndCancelsPreview)
{
    oda::Runtime runtime;
    Workspace window(runtime);
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.addDrawing();
    window.show();
    QApplication::processEvents();
    auto *page = window.current();
    auto *input = window.findChild<QLineEdit *>("command");
    auto enter = [&](QString text)
    {
        input->setText(text);
        QTest::keyClick(input, Qt::Key_Return);
    };
    enter("LINE 0,0 100,0");
    enter("CIRCLE 50,30 15");
    enter("ZOOM_EXTENTS");
    auto near = [&](Point3d p) { return (page->view.project(p) / page->devicePixelRatioF()).toPoint() + QPoint(4, 3); };
    enter("LINE");
    QTest::mouseClick(page, Qt::LeftButton, Qt::NoModifier, near({100, 0}));
    QTest::mouseClick(page, Qt::LeftButton, Qt::NoModifier, near({50, 30}));
    auto line = std::get<Line>(page->session.model().entities.rbegin()->second.geometry);
    EXPECT_DOUBLE_EQ(line.start.x, 100);
    EXPECT_DOUBLE_EQ(line.start.y, 0);
    EXPECT_DOUBLE_EQ(line.end.x, 50);
    EXPECT_DOUBLE_EQ(line.end.y, 30);
    enter("CIRCLE");
    QTest::mouseClick(page, Qt::LeftButton, Qt::NoModifier, near({0, 0}));
    enter("7.25");
    auto circle = std::get<Circle>(page->session.model().entities.rbegin()->second.geometry);
    EXPECT_DOUBLE_EQ(circle.center.x, 0);
    EXPECT_DOUBLE_EQ(circle.center.y, 0);
    EXPECT_DOUBLE_EQ(circle.radius, 7.25);
    input->setText("draft");
    QTest::keyClick(input, Qt::Key_Up);
    EXPECT_EQ(input->text(), "7.25");
    QTest::keyClick(input, Qt::Key_Down);
    EXPECT_EQ(input->text(), "draft");
    enter("LINE");
    enter("1,2");
    QTest::keyClick(input, Qt::Key_Escape);
    EXPECT_FALSE(page->drawingTool());
    EXPECT_EQ(page->session.model().entities.size(), 4u);
    page->setSnapping(false);
    enter("LINE");
    QTest::mouseClick(page, Qt::LeftButton, Qt::NoModifier, near({100, 0}));
    enter("12,13");
    line = std::get<Line>(page->session.model().entities.rbegin()->second.geometry);
    EXPECT_NE(line.start.x, 100);
    EXPECT_DOUBLE_EQ(line.end.y, 13);
    enter("LINE");
    enter("0,0");
    window.addDrawing();
    QApplication::processEvents();
    EXPECT_FALSE(page->drawingTool());
}

TEST(Workspace, DraftingToolsAcceptMouseAndKeyboardWithoutPartialWrites)
{
    oda::Runtime runtime;
    Workspace window(runtime);
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.resize(1420, 860);
    window.addDrawing();
    window.show();
    QApplication::processEvents();
    auto *page = window.current();
    auto &s = page->session;
    auto *input = window.findChild<QLineEdit *>("command");
    auto action = [&](QString id) { return window.findChild<QAction *>("action." + id); };
    auto enter = [&](QString line)
    {
        input->setText(line);
        QTest::keyClick(input, Qt::Key_Return);
    };
    auto click = [&](Point3d point)
    { QTest::mouseClick(page, Qt::LeftButton, Qt::NoModifier, (page->view.project(point) / page->devicePixelRatioF()).toPoint()); };
    for (auto id : {"pline", "rect", "arc", "duplicate", "rotate", "trim", "offset", "ortho"})
        ASSERT_TRUE(action(id));
    EXPECT_EQ(action("ortho")->shortcut(), QKeySequence(Qt::Key_F8));
    action("rect")->trigger();
    enter("0,0");
    enter("100,60");
    ASSERT_EQ(s.model().entities.size(), 1u);
    const auto outline = s.model().entities.begin()->first;
    EXPECT_TRUE(std::get<Polyline>(s.model().entities.at(outline).geometry).closed);
    enter("ZOOM_EXTENTS");
    action("pline")->trigger();
    click({0, 0});
    click({50, 0});
    enter("40,25");
    EXPECT_EQ(s.model().entities.size(), 1u);
    enter("C");
    ASSERT_EQ(s.model().entities.size(), 2u);
    const auto triangle = std::get<Polyline>(s.model().entities.rbegin()->second.geometry);
    EXPECT_TRUE(triangle.closed);
    EXPECT_DOUBLE_EQ(triangle.points.at(1).x, 50);
    enter("PLINE");
    enter("1,1");
    enter("3,4");
    enter("");
    ASSERT_EQ(s.model().entities.size(), 3u);
    EXPECT_FALSE(std::get<Polyline>(s.model().entities.rbegin()->second.geometry).closed);
    enter("UNDO");
    enter("PLINE");
    enter("21,20");
    enter("29,22");
    enter("U");
    enter("55,20");
    enter("43,28");
    click({21, 20});
    ASSERT_EQ(s.model().entities.size(), 3u);
    const auto closed = std::get<Polyline>(s.model().entities.rbegin()->second.geometry);
    ASSERT_TRUE(closed.closed);
    ASSERT_EQ(closed.points.size(), 3u);
    EXPECT_DOUBLE_EQ(closed.points[1].x, 55);
    enter("UNDO");
    action("arc")->trigger();
    enter("30,30");
    enter("50,50");
    enter("70,30");
    ASSERT_EQ(s.model().entities.size(), 3u);
    const auto arc = s.model().entities.rbegin()->first;
    EXPECT_NEAR(std::get<Arc>(s.model().entities.at(arc).geometry).radius, 20, 1e-8);
    auto before = s.model();
    enter("ARC");
    enter("0,0");
    enter("10,0");
    enter("20,0");
    EXPECT_EQ(page->tool(), Canvas::Tool::Arc);
    QTest::keyClick(input, Qt::Key_Escape);
    EXPECT_EQ(firstDifference(before, s.model()), "");
    action("ortho")->setChecked(true);
    enter("LINE");
    enter("10,15");
    click({35, 18});
    auto line = std::get<Line>(s.model().entities.rbegin()->second.geometry);
    EXPECT_DOUBLE_EQ(line.end.y, 15);
    enter("UNDO");
    enter("LINE");
    enter("10,15");
    click({50, 60});
    line = std::get<Line>(s.model().entities.rbegin()->second.geometry);
    EXPECT_DOUBLE_EQ(line.end.x, 50);
    EXPECT_DOUBLE_EQ(line.end.y, 60);
    enter("UNDO");
    action("ortho")->setChecked(false);
    click({50, 50});
    ASSERT_EQ(s.selection().size(), 1u);
    ASSERT_EQ(*s.selection().begin(), arc);
    action("duplicate")->trigger();
    enter("0,0");
    enter("0,-10");
    ASSERT_EQ(s.model().entities.size(), 4u);
    EXPECT_NEAR(std::get<Arc>(s.model().entities.rbegin()->second.geometry).center.y, 20, 1e-8);
    action("rotate")->trigger();
    enter("50,30");
    enter("90");
    EXPECT_NEAR(arcPoint(std::get<Arc>(s.model().entities.at(arc).geometry), 0.5).x, 30, 1e-8);
    enter("UNDO");
    enter("UNDO");
    EXPECT_EQ(firstDifference(before, s.model()), "");
    click({100, 30});
    ASSERT_EQ(s.selection().size(), 1u);
    ASSERT_EQ(*s.selection().begin(), outline);
    action("offset")->trigger();
    enter("3");
    const auto pixel = page->view.project({80, 40}) / page->devicePixelRatioF();
    QMouseEvent hover(QEvent::MouseMove, pixel, Qt::NoButton, Qt::NoButton, Qt::NoModifier);
    const auto screen = page->grab().toImage();
    QApplication::sendEvent(page, &hover);
    ASSERT_TRUE(QTest::qWaitFor([&] { return page->grab().toImage() != screen; }, 1500));
    EXPECT_EQ(firstDifference(before, s.model()), "");
    EXPECT_TRUE(window.grab().save("offset-preview.png"));
    click({80, 40});
    ASSERT_EQ(s.model().entities.size(), 4u);
    EXPECT_TRUE(std::get<Polyline>(s.model().entities.rbegin()->second.geometry).closed);
    EXPECT_TRUE(window.grab().save("drafting.png"));
    enter("UNDO");
    EXPECT_EQ(firstDifference(before, s.model()), "");
}

TEST(Workspace, DraftingAnnotationsAndBlockPlacement)
{
    oda::Runtime runtime;
    Workspace window(runtime);
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.resize(1550, 930);
    window.addDrawing();
    window.show();
    QApplication::processEvents();
    auto *page = window.current();
    auto &s = page->session;
    auto action = [&](QString name)
    {
        auto *act = window.findChild<QAction *>("action." + name);
        ASSERT_TRUE(act && act->isEnabled());
        act->trigger();
    };
    auto click = [&](Point3d point)
    { QTest::mouseClick(page, Qt::LeftButton, Qt::NoModifier, (page->view.project(point) / page->devicePixelRatioF()).toPoint()); };
    page->execute("RECTANG 0,0 120,60");
    page->execute("CIRCLE 15,15 6");
    page->execute("ZOOM_EXTENTS");
    click({21, 15});
    ASSERT_EQ(s.selection().size(), 1u);

    page->execute("BLOCK 安装孔 15,15");
    QTimer::singleShot(0,
                       [&]
                       {
                           auto *d = window.findChild<QDialog *>("blockManager");
                           ASSERT_TRUE(d);
                           auto *filter = d->findChild<QLineEdit *>("blockSearch");
                           auto *insert = d->findChild<QPushButton *>("insertBlock");
                           ASSERT_TRUE(filter && insert);
                           filter->setText("空结果");
                           EXPECT_FALSE(insert->isEnabled());
                           filter->setText("安装");
                           EXPECT_TRUE(insert->isEnabled());
                           filter->clear();
                           EXPECT_TRUE(d->grab().save("block-manager.png"));
                           d->accept();
                       });
    action("blocks");
    ASSERT_EQ(page->tool(), Canvas::Tool::Insert);
    page->execute("105,15");
    auto ref = s.model().entities.rbegin()->first;
    page->execute("INSERT 安装孔 105,45");
    page->execute("INSERT 安装孔 15,45");
    action("dimdiameter");
    page->execute("28,28");
    action("dimlinear");
    page->execute("0,0");
    page->execute("120,0");
    page->execute("60,-12");
    action("dimvertical");
    page->execute("120,0");
    page->execute("120,60");
    page->execute("134,30");
    QTimer::singleShot(0,
                       [&]
                       {
                           auto *d = window.findChild<QDialog *>("textForm");
                           ASSERT_TRUE(d);
                           d->findChild<QLineEdit *>("textContent")->setText("安装板  W120 × H60");
                           d->accept();
                       });
    action("text");
    page->execute("37,29");
    page->execute("ZOOM_EXTENTS");
    EXPECT_EQ(s.model().blocks.at(L"安装孔").references, 3);
    ASSERT_EQ(s.model().entities.size(), 9u);
    click({111, 15});
    EXPECT_EQ(s.selection().count(ref), 1u);
    QTest::keyClick(page, Qt::Key_Escape);
    QApplication::processEvents();
    EXPECT_TRUE(window.grab().save("engineering-drawing.png"));
    QTemporaryDir dir;
    auto path = dir.filePath("标注图" CAD_FILE_EXT).toStdWString();
    s.saveCopy(path);
    auto doc = oda::Drawing::open(runtime, path);
    EXPECT_EQ(firstDifference(s.model(), doc->snapshot()), "");
}

TEST(Workspace, DraftingPickExtendFilletAndArray)
{
    oda::Runtime runtime;
    Workspace window(runtime);
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.addDrawing();
    window.show();
    QApplication::processEvents();
    auto *page = window.current();
    auto &s = page->session;
    auto click = [&](Point3d point)
    { QTest::mouseClick(page, Qt::LeftButton, Qt::NoModifier, (page->view.project(point) / page->devicePixelRatioF()).toPoint()); };
    page->execute("LINE 0,0 35,0");
    page->execute("LINE 50,-5 50,25");
    page->execute("ZOOM_EXTENTS");
    click({50, 15});
    page->execute("EXTEND");
    click({32, 0});
    EXPECT_NEAR(std::get<Line>(s.model().entities.begin()->second.geometry).end.x, 50, 1e-8);
    auto before = s.model();
    page->execute("FILLET");
    page->execute("5");
    click({40, 0});
    QTest::keyClick(page, Qt::Key_Escape);
    EXPECT_EQ(firstDifference(s.model(), before), "");
    page->execute("FILLET");
    page->execute("5");
    click({40, 0});
    click({50, 13});
    EXPECT_EQ(s.model().entities.size(), 3u);
    page->execute("UNDO");
    EXPECT_EQ(firstDifference(s.model(), before), "");
    click({20, 0});
    page->execute("MIRROR");
    page->execute("0,1");
    page->execute("1,1");
    EXPECT_EQ(s.model().entities.size(), 3u);
    QTimer::singleShot(0,
                       [&]
                       {
                           auto *d = window.findChild<QDialog *>("arrayForm");
                           ASSERT_TRUE(d);
                           d->accept();
                       });
    page->execute("ARRAY");
    EXPECT_EQ(s.model().entities.size(), 8u);
    page->execute("UNDO");
    EXPECT_EQ(s.model().entities.size(), 3u);
}

TEST(Workspace, DraftingTrimPicksOnlyTargetAndUndoesInOneStep)
{
    oda::Runtime runtime;
    Workspace window(runtime);
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.addDrawing();
    window.show();
    QApplication::processEvents();
    auto *page = window.current();
    auto &s = page->session;
    page->execute("LINE 0,0 100,0");
    auto id = s.model().entities.begin()->first;
    page->execute("LINE 40,-15 40,15");
    page->execute("ZOOM_EXTENTS");
    auto click = [&](Point3d point)
    { QTest::mouseClick(page, Qt::LeftButton, Qt::NoModifier, (page->view.project(point) / page->devicePixelRatioF()).toPoint()); };
    click({40, 10});
    ASSERT_EQ(s.selection().size(), 1u);
    const auto before = s.model();
    window.findChild<QAction *>("action.trim")->trigger();
    ASSERT_EQ(page->tool(), Canvas::Tool::Trim);
    click({40, 10});
    EXPECT_EQ(firstDifference(s.model(), before), "");
    const auto pixel = page->view.project({80, 0}) / page->devicePixelRatioF();
    QMouseEvent hover(QEvent::MouseMove, pixel, Qt::NoButton, Qt::NoButton, Qt::NoModifier);
    const auto normal = page->grab().toImage();
    QApplication::sendEvent(page, &hover);
    ASSERT_TRUE(QTest::qWaitFor([&] { return page->grab().toImage() != normal; }, 1500));
    EXPECT_TRUE(window.grab().save("trim-preview.png"));
    EXPECT_EQ(firstDifference(s.model(), before), "");
    QTest::keyClick(page, Qt::Key_Escape);
    EXPECT_EQ(page->grab().toImage(), normal);
    page->execute("TRIM");
    click({80, 0});
    EXPECT_NEAR(std::get<Line>(s.model().entities.at(id).geometry).end.x, 40, 1e-8);
    EXPECT_EQ(page->tool(), Canvas::Tool::Select);
    page->execute("UNDO");
    EXPECT_EQ(firstDifference(s.model(), before), "");
}

TEST(Workspace, RecentFilesReopenOnceAndSettingsRoundTrip)
{
    QTemporaryDir dir;
    const auto file = dir.filePath("图 & 1" CAD_FILE_EXT);
    const auto prefs = dir.filePath("workspace.ini");
    oda::Runtime runtime;
    oda::Drawing::create(runtime)->saveCopy(file.toStdWString());
    auto snap = [](Workspace &window) -> QAction *
    {
        for (auto *a : window.findChildren<QAction *>())
            if (a->shortcut() == QKeySequence(Qt::Key_F9))
                return a;
        return nullptr;
    };
    {
        Workspace window(runtime, dir.path());
        window.loadPreferences(prefs);
        window.addDrawing(file);
        auto *first = window.current();
        window.addDrawing();
        window.addDrawing(file);
        EXPECT_EQ(window.current(), first);
        EXPECT_EQ(window.findChild<QTabWidget *>("documents")->count(), 2);
        ASSERT_TRUE(snap(window));
        snap(window)->setChecked(false);
        window.findChild<QAction *>("action.ortho")->setChecked(true);
        window.findChild<QAction *>("action.grid")->setChecked(false);
        ASSERT_TRUE(window.close());
    }
    Workspace next(runtime, dir.path());
    next.loadPreferences(prefs);
    ASSERT_TRUE(snap(next));
    EXPECT_FALSE(snap(next)->isChecked());
    EXPECT_TRUE(next.findChild<QAction *>("action.ortho")->isChecked());
    EXPECT_FALSE(next.findChild<QAction *>("action.grid")->isChecked());
    auto *recent = next.findChild<QMenu *>("recentFiles");
    ASSERT_TRUE(recent);
    recent->aboutToShow();
    ASSERT_EQ(recent->actions().size(), 3);
    recent->actions().first()->trigger();
    ASSERT_TRUE(next.current());
    EXPECT_EQ(next.current()->path(), file);
    recent->actions().last()->trigger();
    recent->aboutToShow();
    EXPECT_FALSE(recent->actions().first()->isEnabled());
}

TEST(Workspace, CancellingExitPreservesRecoveryForEarlierDiscardChoices)
{
    QTemporaryDir dir;
    oda::Runtime runtime;
    Workspace window(runtime, dir.path());
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.addDrawing();
    auto *first = window.current();
    first->session.execute("CIRCLE 1,2 3");
    window.addDrawing();
    auto *second = window.current();
    second->session.execute("CIRCLE 4,5 6");
    window.checkpoint();
    ASSERT_TRUE(first->recovery && second->recovery);
    const auto path = first->recovery->entry().generations.first();
    int prompts = 0;
    QTimer answer;
    QObject::connect(&answer, &QTimer::timeout,
                     [&]
                     {
                         if (auto *prompt = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                         {
                             prompt->setAttribute(Qt::WA_DontShowOnScreen);
                             const auto choice = ++prompts == 2 ? QMessageBox::Cancel : QMessageBox::Discard;
                             prompt->button(choice)->click();
                         }
                     });
    answer.start(15);
    EXPECT_FALSE(window.close());
    ASSERT_EQ(prompts, 2);
    EXPECT_TRUE(QFile::exists(path));
    EXPECT_TRUE(first->session.modified());
    EXPECT_TRUE(second->session.modified());
    EXPECT_TRUE(window.close());
    EXPECT_EQ(prompts, 4);
    EXPECT_FALSE(QFile::exists(path));
    EXPECT_TRUE(RecoverySlot::pending(dir.path()).empty());
}
} // namespace pythonoda

int main(int argc, char **argv)
{
    pythonoda::ui::enableHighDpi();
    QApplication app(argc, argv);
    QApplication::setApplicationName(CAD_PRODUCT_NAME);
    pythonoda::ui::configureDesktop(app);
    // 只在测试程序的专用子进程模拟断电式退出，不关闭桌面上的真实 CAD 实例。
    if (app.arguments().size() == 3 && app.arguments().at(1) == "--write-recovery-fixture")
    {
        pythonoda::oda::Runtime runtime;
        pythonoda::Workspace window(runtime, app.arguments().at(2));
        window.addDrawing();
        for (int i = 1; i <= 3; ++i)
        {
            window.current()->session.execute(QString("CIRCLE %1,1 2").arg(i));
            window.checkpoint();
        }
        if (!window.current()->recovery || window.current()->recovery->entry().generations.size() != 2)
            return 4;
        std::puts("checkpoint-ready");
        std::fflush(stdout);
        return app.exec();
    }
    testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
