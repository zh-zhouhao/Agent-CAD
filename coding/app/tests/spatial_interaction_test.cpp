#include "workspace/workspace.h"
#include <QAction>
#include <QApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFocusEvent>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPushButton>
#include <QTableWidget>
#include <QTest>
#include <QToolButton>
#include <gtest/gtest.h>

namespace agentcad
{
namespace
{
/// 向画布发送一个带给定状态的鼠标移动事件。
/// @param page 接收事件的画布。
/// @param pixel 逻辑像素位置。
/// @param button 移动期间保持的鼠标按钮。
/// @param modifiers 同时按住的键盘修饰键。
void movePointer(Canvas *page, QPoint pixel, Qt::MouseButton button = Qt::LeftButton, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
{
    // 无头回归不移动用户的系统光标，直接向 QWidget 发送与实际手势一致的移动事件。
    QMouseEvent event(QEvent::MouseMove, pixel, Qt::NoButton, button, modifiers);
    QApplication::sendEvent(page, &event);
}

/// 模拟从按下到释放的完整画布拖动。
/// @param page 接收事件的画布。
/// @param start 按下位置。
/// @param end 释放位置。
/// @param button 触发拖动的鼠标按钮。
/// @param modifiers 拖动时的键盘修饰键。
void drag(Canvas *page, QPoint start, QPoint end, Qt::MouseButton button = Qt::LeftButton, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
{
    QTest::mousePress(page, button, modifiers, start);
    movePointer(page, end, button, modifiers);
    QTest::mouseRelease(page, button, modifiers, end);
}
} // namespace

/// 验证二维与三维各保存独立取景，并可通过手势环绕。
TEST(Workspace, DraftingIndependentCamerasAndOrbitGestures)
{
    Workspace window;
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.resize(1240, 830);
    window.addDrawing();
    window.show();
    QApplication::processEvents();
    auto *page = window.current();
    auto *plan = page->findChild<QToolButton *>("mode2d");
    auto *space = page->findChild<QToolButton *>("mode3d");
    ASSERT_TRUE(plan && space && plan->isVisible() && space->isVisible());
    EXPECT_TRUE(plan->isChecked());
    auto center = page->rect().center();
    page->execute("LINE 0,0 30,5");
    page->view.pan({12, 81});
    page->view.zoomAt({110, 150}, 1.3);
    const auto drawingOrigin = page->view.project({});
    page->execute("BOX 0,0,0 40 20 12");
    EXPECT_TRUE(space->isChecked());
    const auto revision = page->session.revision();
    const auto selection = page->session.selection();
    const auto first = page->orientation();
    drag(page, center, center + QPoint(30, 6), Qt::LeftButton, Qt::AltModifier);
    EXPECT_NE(page->orientation().azimuth, first.azimuth);
    drag(page, center, center + QPoint(-30, -6), Qt::MiddleButton, Qt::ShiftModifier);
    EXPECT_NEAR(first.azimuth, page->orientation().azimuth, 1e-10);
    EXPECT_NEAR(first.elevation, page->orientation().elevation, 1e-10);
    drag(page, center, center + QPoint(19, 31), Qt::MiddleButton);
    const Point3d pivot{20, 10, 6};
    const auto anchor = page->view.project(pivot);
    drag(page, center, center + QPoint(80, 44), Qt::RightButton);
    EXPECT_NE(first.azimuth, page->orientation().azimuth);
    EXPECT_NE(first.elevation, page->orientation().elevation);
    EXPECT_LT(QLineF(anchor, page->view.project(pivot)).length(), 1e-6);
    const auto modelOrigin = page->view.project({});
    QTest::mouseClick(plan, Qt::LeftButton);
    EXPECT_TRUE(page->topView());
    EXPECT_FALSE(page->spatialMode());
    EXPECT_EQ(drawingOrigin, page->view.project({}));
    QTest::mouseClick(space, Qt::LeftButton);
    EXPECT_TRUE(page->spatialMode());
    EXPECT_EQ(modelOrigin, page->view.project({}));
    QTest::mousePress(page, Qt::LeftButton, Qt::AltModifier, center);
    movePointer(page, center + QPoint(40, 12), Qt::LeftButton, Qt::AltModifier);
    QTest::keyClick(page, Qt::Key_Escape);
    QTest::mouseRelease(page, Qt::LeftButton, Qt::AltModifier, center);
    EXPECT_EQ(modelOrigin, page->view.project({}));
    page->execute("VTOP");
    EXPECT_TRUE(page->spatialMode() && page->topView());
    page->activate(Canvas::Tool::Line);
    EXPECT_TRUE(plan->isChecked());
    EXPECT_FALSE(page->spatialMode());
    EXPECT_EQ(page->session.revision(), revision);
    EXPECT_EQ(page->session.selection(), selection);
    window.addDrawing();
    EXPECT_FALSE(window.current()->spatialMode());
    window.current()->execute("MODE3D");
    EXPECT_FALSE(page->spatialMode());
}

/// 画布右上角既可正常点选，也可像其他位置一样发起和取消右键环绕。
TEST(Workspace, DraftingOrbitDoesNotReserveCanvasCorner)
{
    Canvas page(std::make_unique<occt::Document>(), "画布导航");
    page.setAttribute(Qt::WA_DontShowOnScreen);
    page.resize(800, 520);
    page.show();
    QApplication::processEvents();
    page.execute("BOX 0,0,0 20 20 10");
    page.execute("VTOP");
    const auto revision = page.session.revision();
    const auto id = *page.session.selection().begin();
    const auto corner = QPoint(page.width() - 72, 63);
    const auto ratio = page.devicePixelRatioF();
    page.view.pan(corner * ratio - page.view.project({10, 10, 5}));
    page.refresh();
    page.session.select({}, false, false);
    QTest::mouseClick(&page, Qt::LeftButton, Qt::NoModifier, corner);
    EXPECT_EQ(page.session.selection(), std::set<Handle>{id});
    const auto before = page.view.project({});
    QTest::mouseClick(&page, Qt::RightButton, Qt::NoModifier, corner);
    EXPECT_EQ(before, page.view.project({}));
    const auto end = corner + QPoint(-64, 48);
    QTest::mousePress(&page, Qt::RightButton, Qt::NoModifier, corner);
    movePointer(&page, end, Qt::RightButton);
    EXPECT_FALSE(page.topView());
    QTest::keyClick(&page, Qt::Key_Escape);
    QTest::mouseRelease(&page, Qt::RightButton, Qt::NoModifier, end);
    EXPECT_TRUE(page.topView());
    EXPECT_EQ(before, page.view.project({}));
    EXPECT_EQ(page.session.selection(), std::set<Handle>{id});
    page.execute("MODE2D");
    drag(&page, corner, end, Qt::RightButton);
    EXPECT_FALSE(page.spatialMode());
    EXPECT_EQ(page.session.revision(), revision);
}

/// 视图命令和脚本都只改变当前画布。脚本异常时，显示范围和图纸一起维持原状。
TEST(Workspace, DraftingSelectionViewsAreTemporaryAndTransactional)
{
    Workspace window;
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.resize(1240, 820);
    window.addDrawing();
    window.show();
    QApplication::processEvents();
    auto *page = window.current();
    auto &s = page->session;
    auto *zoom = window.findChild<QAction *>("action.zoomSelection");
    auto *isolate = window.findChild<QAction *>("action.isolateObjects");
    auto *restore = page->findChild<QToolButton *>("restoreObjects");
    ASSERT_TRUE(zoom && isolate && restore);
    EXPECT_FALSE(zoom->isEnabled());
    EXPECT_THROW(page->execute("ZOOM_SELECTION"), std::invalid_argument);
    page->execute("BOX 0,0,0 20 20 10");
    const auto first = *s.selection().begin();
    page->execute("BOX 300,0,0 20 20 10");
    const auto second = *s.selection().begin();
    const auto revision = s.revision();
    const auto initial = page->view.framing().scale;
    s.startRecording();
    ASSERT_TRUE(zoom->isEnabled() && isolate->isEnabled());
    zoom->trigger();
    EXPECT_GT(page->view.framing().scale, 2 * initial);
    EXPECT_TRUE(page->view.hiddenObjects().empty());
    isolate->trigger();
    EXPECT_EQ(page->view.hiddenObjects(), std::set<Handle>{first});
    EXPECT_EQ(s.selection(), std::set<Handle>{second});
    EXPECT_TRUE(s.model().visible(first));
    ASSERT_TRUE(restore->isVisible());
    QTest::mouseClick(restore, Qt::LeftButton);
    EXPECT_FALSE(restore->isVisible());
    EXPECT_NEAR(page->view.framing().scale, initial, 1e-8);
    auto run = [&](QString body) { window.scripts.console(*page, "import cad\n" + body, true); };
    EXPECT_THROW(run("cad.ops.execute('ISOLATEOBJECTS')\nraise ValueError('cancel')"), std::runtime_error);
    EXPECT_TRUE(page->view.hiddenObjects().empty());
    run("cad.ops.execute('ISOLATEOBJECTS')\ncad.ops.execute('ZOOM_SELECTION')");
    EXPECT_EQ(page->view.hiddenObjects(), std::set<Handle>{first});
    run("cad.ops.execute('SHOWALL')\ncad.ops.execute('HIDEOBJECTS')");
    EXPECT_EQ(page->view.hiddenObjects(), std::set<Handle>{second});
    EXPECT_TRUE(s.selection().empty());
    EXPECT_FALSE(zoom->isEnabled());
    EXPECT_THROW(run("cad.draw.sphere((1,2,3), 2)\ncad.ops.execute('ISOLATEOBJECTS')"), std::invalid_argument);
    EXPECT_EQ(s.model().entities.size(), 2u);
    EXPECT_EQ(page->view.hiddenObjects(), std::set<Handle>{second});
    page->execute("MODE2D");
    EXPECT_TRUE(page->view.hiddenObjects().empty());
    EXPECT_FALSE(restore->isVisible());
    EXPECT_EQ(s.revision(), revision);
    EXPECT_TRUE(s.stopRecording().empty());
}

/// 实体检查、尺寸报告和 Python 查询共用内核几何，不创建绘图操作。
TEST(Workspace, DraftingMeasuresSolidsAndClearsStaleResults)
{
    Workspace window;
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.resize(1240, 820);
    window.addDrawing();
    window.show();
    QApplication::processEvents();
    auto *page = window.current();
    auto &s = page->session;
    auto *check = window.findChild<QAction *>("action.check3d");
    auto *distance = window.findChild<QAction *>("action.dist3d");
    ASSERT_TRUE(check && distance);
    page->execute("BOX 0,0,0 20 10 5");
    ASSERT_TRUE(check->isEnabled());
    EXPECT_FALSE(distance->isEnabled());
    check->trigger();
    const auto *info = std::get_if<SolidInspection>(page->measurement());
    ASSERT_TRUE(info && info->valid);
    EXPECT_NEAR(info->area, 700, 1e-6);
    const auto first = *s.selection().begin();
    page->execute("BOX 25,0,0 10 10 5");
    EXPECT_FALSE(page->measurement());
    s.select({first}, true, false);
    page->changed();
    const auto revision = s.revision();
    ASSERT_TRUE(distance->isEnabled());
    s.startRecording();
    distance->trigger();
    const auto *gap = std::get_if<Clearance>(page->measurement());
    ASSERT_TRUE(gap);
    EXPECT_NEAR(gap->distance, 5, 1e-7);
    drag(page, page->rect().center(), page->rect().center() + QPoint(40, 10), Qt::RightButton);
    ASSERT_TRUE(page->measurement());
    ASSERT_TRUE(page->grab().save("clearance.png"));
    window.scripts.console(*page, R"PY(
import cad
a, b = cad.context.selection
report = a.inspect_solid()
assert report["valid"] and report["edges"] == 12
assert abs(report["area"] - 700) < 1e-6
assert abs(a.clearance_to(b)["distance"] - 5) < 1e-6
)PY",
                           true);
    EXPECT_EQ(s.revision(), revision);
    EXPECT_TRUE(s.stopRecording().empty());
    QTest::keyClick(page, Qt::Key_Escape);
    EXPECT_FALSE(page->measurement());
    EXPECT_EQ(s.selection().size(), 2u);
    page->execute("DIST3D");
    page->execute("MODE2D");
    EXPECT_FALSE(page->measurement());
    page->execute("MODE3D");
    page->execute("DIST3D");
    page->execute("MOVE 10,0,0");
    EXPECT_FALSE(page->measurement());
}

/// 查询模式可连续读数。鼠标手势不应把查询误转成实体拖动或绘图录制步骤。
TEST(Workspace, DraftingInspectsFacesEdgesAndVerticesInCanvas)
{
    Workspace window;
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.resize(1240, 820);
    window.addDrawing();
    window.show();
    QApplication::processEvents();
    auto *page = window.current();
    auto &s = page->session;
    auto *face = window.findChild<QAction *>("action.faceinfo");
    ASSERT_TRUE(face);
    EXPECT_FALSE(face->isEnabled());
    page->execute("BOX 0,0,0 20 10 5");
    page->execute("VTOP");
    page->execute("WIREFRAME");
    const auto revision = s.revision();
    const auto original = s.selection();
    s.startRecording();
    auto pixel = [&](Point3d p) { return (page->view.project(p) / page->devicePixelRatioF()).toPoint(); };
    auto hit = [&] { return std::get_if<occt::TopologyHit>(page->measurement()); };
    ASSERT_TRUE(face->isEnabled());
    face->trigger();
    QTest::mouseClick(page, Qt::LeftButton, Qt::NoModifier, QPoint(7, 90));
    EXPECT_FALSE(hit());
    QTest::keyClick(page, Qt::Key_Escape);
    EXPECT_EQ(s.selection(), original);
    face->trigger();
    drag(page, pixel({5, 5, 5}), pixel({8, 8, 5}));
    ASSERT_TRUE(hit() && hit()->area && hit()->normal);
    EXPECT_NEAR(*hit()->area, 200, 1e-7);
    EXPECT_NEAR(hit()->normal->z, 1, 1e-7);
    page->execute("EDGEINFO");
    QTest::mouseClick(page, Qt::LeftButton, Qt::NoModifier, pixel({10, 0, 5}));
    ASSERT_TRUE(hit() && hit()->length);
    EXPECT_NEAR(*hit()->length, 20, 1e-7);
    ASSERT_TRUE(page->grab().save("edge-query.png"));
    QTest::keyClick(page, Qt::Key_Delete);
    EXPECT_EQ(s.revision(), revision);
    QTest::mouseClick(page, Qt::LeftButton, Qt::NoModifier, pixel({10, 5, 5}));
    EXPECT_FALSE(hit());
    QTest::mouseClick(page, Qt::LeftButton, Qt::NoModifier, pixel({20, 5, 5}));
    ASSERT_TRUE(hit() && hit()->length);
    EXPECT_NEAR(*hit()->length, 10, 1e-7);
    page->execute("VERTEXINFO");
    QTest::mouseClick(page, Qt::LeftButton, Qt::NoModifier, pixel({20, 10, 5}));
    ASSERT_TRUE(hit());
    EXPECT_EQ(hit()->kind, occt::PickKind::Vertex);
    EXPECT_NEAR(hit()->point.z, 5, 1e-7);
    const auto anchor = page->view.project(hit()->point);
    drag(page, page->rect().center(), page->rect().center() + QPoint(50, 30), Qt::RightButton);
    ASSERT_TRUE(hit());
    EXPECT_LT(QLineF(anchor, page->view.project(hit()->point)).length(), 1e-6);
    QTest::keyClick(page, Qt::Key_Escape);
    EXPECT_FALSE(page->measurement());
    EXPECT_EQ(s.selection(), original);
    EXPECT_EQ(s.revision(), revision);
    EXPECT_TRUE(s.stopRecording().empty());
}

/// 验证实体拖动可预览、取消和一次提交。
TEST(Workspace, DraftingSolidDragPreviewsCancelsAndCommitsOnce)
{
    Workspace window;
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.resize(1460, 940);
    window.addDrawing();
    window.show();
    QApplication::processEvents();
    auto *page = window.current();
    auto &session = page->session;
    page->execute("BOX 0,0,0 60 40 20");
    const auto box = *session.selection().begin();
    const auto revision = session.revision();
    const auto ratio = page->devicePixelRatioF();
    // 读取指定实体的三维包围盒中心。
    // 参数 id 为实体句柄。
    auto center = [&](Handle id) { return std::get<SolidInfo>(session.model().entities.at(id).geometry).extents->center(); };
    // 把实体包围盒中心换算成 Qt 鼠标事件使用的逻辑像素位置。
    // 参数 id 为实体句柄。
    auto pixel = [&](Handle id) { return (page->view.project(center(id)) / ratio).toPoint(); };
    session.startRecording();
    const auto start = pixel(box);
    const auto axis = start - QPoint(0, 54);
    const auto end = axis - QPoint(0, 45);
    QTest::mousePress(page, Qt::LeftButton, Qt::NoModifier, axis);
    movePointer(page, end);
    ASSERT_TRUE(page->grab().save("solid-drag.png"));
    EXPECT_EQ(session.revision(), revision);
    EXPECT_EQ(session.recordedCount(), 0u);
    QTest::keyClick(page, Qt::Key_Escape);
    QTest::mouseRelease(page, Qt::LeftButton, Qt::NoModifier, end);
    EXPECT_EQ(session.selection().count(box), 1u);
    EXPECT_EQ(session.revision(), revision);
    drag(page, axis, end);
    const auto deltaZ = 45 * ratio / std::abs(page->view.projectVector({0, 0, 1}).y());
    EXPECT_NEAR(center(box).x, 30, 1e-6);
    EXPECT_NEAR(center(box).y, 20, 1e-6);
    EXPECT_NEAR(center(box).z, 10 + deltaZ, 1e-6);
    EXPECT_EQ(session.recordedCount(), 1u);
    auto recording = session.stopRecording();
    ASSERT_EQ(recording.size(), 1u);
    EXPECT_NEAR(std::get<MoveEntity>(recording[0].edits[0].operation).delta.z, deltaZ, 1e-6);
    page->execute("UNDO");
    EXPECT_EQ(session.revision(), revision);
    page->execute("REDO");
    EXPECT_NEAR(center(box).z, 10 + deltaZ, 1e-6);
    page->execute("VFRONT");
    session.select({}, false, false);
    const auto from = pixel(box);
    const auto before = center(box);
    drag(page, from, from + QPoint(49, 27));
    EXPECT_EQ(session.selection().count(box), 1u);
    EXPECT_NEAR(center(box).y, before.y, 1e-6);
    EXPECT_EQ(pixel(box), from + QPoint(49, 27));
    page->execute("LAYLOCK 0");
    const auto locked = session.revision();
    const auto pos = pixel(box);
    drag(page, pos, pos + QPoint(50, 20));
    EXPECT_EQ(session.revision(), locked);
    EXPECT_EQ(pixel(box), pos);
}

/// 验证成组拖动遵守选集、文档修订和二维工具约束。
TEST(Workspace, DraftingGroupDragHonorsSelectionRevisionAndPlanarTools)
{
    Canvas page(std::make_unique<occt::Document>(), "组移动");
    page.setAttribute(Qt::WA_DontShowOnScreen);
    page.resize(900, 670);
    page.show();
    QApplication::processEvents();
    auto &session = page.session;
    page.execute("BOX 0,0,0 30 30 15");
    const auto a = *session.selection().begin();
    page.execute("BOX 50,0,0 30 30 15");
    const auto b = *session.selection().begin();
    page.execute("VTOP");
    // 把模型空间点投影成 Qt 鼠标事件坐标。
    // 参数 p 为要投影的模型点。
    auto pixel = [&](Point3d p) { return (page.view.project(p) / page.devicePixelRatioF()).toPoint(); };
    const auto from = pixel({15, 15});
    QTest::mouseClick(&page, Qt::LeftButton, Qt::ShiftModifier, from);
    ASSERT_EQ(session.selection().size(), 2u);
    auto before = session.model();
    const auto delta = QPoint(25, 37);
    session.startRecording();
    drag(&page, from, from + delta);
    auto log = session.stopRecording();
    ASSERT_EQ(log.size(), 1u);
    EXPECT_EQ(log.front().edits.size(), 2u);
    EXPECT_EQ(session.selection().size(), 2u);
    for (auto id : {a, b})
    {
        auto bounds = std::get<SolidInfo>(session.model().entities.at(id).geometry).extents;
        EXPECT_NEAR(bounds->center().z, 7.5, 1e-6);
        EXPECT_EQ(pixel(bounds->center()), pixel({id == a ? 15. : 65., 15}) + delta);
    }
    page.execute("UNDO");
    EXPECT_EQ(firstDifference(before, session.model()), "");
    QTest::mousePress(&page, Qt::LeftButton, Qt::NoModifier, from);
    movePointer(&page, from + delta);
    session.select({b}, false, false);
    QTest::mouseRelease(&page, Qt::LeftButton, Qt::NoModifier, from + delta);
    EXPECT_EQ(firstDifference(before, session.model()), "");
    drag(&page, {30, 65}, {860, 635});
    EXPECT_EQ(session.selection().size(), 2u);
    page.execute("MODE2D");
    page.execute("LINE 0,60 80,60");
    page.execute("ZOOM_EXTENTS");
    auto line = session.model().entities.rbegin()->first;
    session.select({line}, false, false);
    const auto mid = pixel({40, 60});
    drag(&page, mid, mid + delta);
    const auto edge = std::get<Line>(session.model().entities.at(line).geometry);
    EXPECT_EQ(pixel(edge.start), pixel({0, 60}) + delta);
    EXPECT_EQ(edge.start.z, 0);
}

/// 验证双击实体可以同时修改三维尺寸与中心位置。
TEST(Workspace, DraftingDoubleClickEditsSolidDimensionsAndCenterTogether)
{
    Workspace window;
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.resize(1340, 870);
    window.addDrawing();
    window.show();
    QApplication::processEvents();
    auto *page = window.current();
    auto &session = page->session;
    page->execute("BOX 0,0,0 60 40 20");
    const auto id = *session.selection().begin();
    const auto revision = session.revision();
    session.startRecording();
    bool edited = false;
    QTimer::singleShot(0, page,
                       // 先提交无效尺寸验证拒绝路径，再输入正确的包围盒数据并提交。
                       [&]
                       {
                           auto *form = page->findChild<QDialog *>("solidEditor");
                           if (!form)
                               return;
                           auto *size = form->findChild<QLineEdit *>("solidSizeX");
                           auto *z = form->findChild<QLineEdit *>("solidCenterZ");
                           auto *apply = form->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok);
                           size->setText("0");
                           apply->click();
                           EXPECT_TRUE(form->isVisible());
                           EXPECT_EQ(session.revision(), revision);
                           size->setText("75");
                           z->setText("22");
                           EXPECT_TRUE(form->grab().save("solid-editor.png"));
                           apply->click();
                           if (form->isVisible())
                               form->reject();
                           else
                               edited = true;
                       });
    const auto p = page->view.project({30, 20, 10}) / page->devicePixelRatioF();
    QTest::mouseDClick(page, Qt::LeftButton, Qt::NoModifier, p.toPoint());
    ASSERT_TRUE(edited);
    const auto &solid = std::get<SolidInfo>(session.model().entities.at(id).geometry);
    EXPECT_NEAR(solid.extents->size().x, 75, 1e-5);
    EXPECT_NEAR(solid.extents->center().z, 22, 1e-5);
    ASSERT_TRUE(page->ready());
    const auto log = session.stopRecording();
    ASSERT_EQ(log.size(), 1u);
    EXPECT_EQ(log[0].edits.size(), 2u);
    auto *grid = window.findChild<QTableWidget *>("properties");
    ASSERT_TRUE(grid);
    const auto items = grid->findItems("中心 XYZ", Qt::MatchExactly);
    ASSERT_EQ(items.size(), 1);
    EXPECT_EQ(grid->item(items[0]->row(), 1)->data(Qt::UserRole).toString(), "EDIT3D");
    page->execute("UNDO");
    EXPECT_EQ(session.revision(), revision);
    EXPECT_THROW(page->execute("SCALE3D -2"), std::invalid_argument);
    EXPECT_THROW(page->execute("SCALE3D 1,2"), std::invalid_argument);
    EXPECT_THROW(page->execute("SCALE3D 0,1,1"), std::invalid_argument);
    EXPECT_EQ(session.revision(), revision);
    page->execute("SCALE3D 2,1,0.5");
    EXPECT_NEAR(std::get<SolidInfo>(session.model().entities.at(id).geometry).extents->size().x, 120, 1e-5);
}

/// 验证控制台只在成功提交后且新实体可见时才切到三维模式。
TEST(PythonHost, ConsoleOnlySwitchesModeAfterCommittingVisibleSolids)
{
    Workspace window;
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.resize(1200, 760);
    window.addDrawing();
    window.show();
    QApplication::processEvents();
    auto *page = window.current();
    // 补齐 CAD 模块导入，并在当前图纸的控制台运行代码块。
    // 参数 body 为导入后执行的 Python 源码。
    auto run = [&](QString body) { window.scripts.console(*page, "import cad\n" + body, true); };
    EXPECT_THROW(run("cad.draw.box((0,0,0), 30, 8, 5)\nraise ValueError('cancel')"), std::runtime_error);
    EXPECT_TRUE(page->session.model().entities.empty());
    EXPECT_FALSE(page->spatialMode());
    run("cad.draw.box((0,0,0), 30, 8, 5).delete()");
    EXPECT_FALSE(page->spatialMode());
    run("cad.draw.box((0,0,0), 30, 8, 5)");
    EXPECT_TRUE(page->spatialMode());
    EXPECT_FALSE(page->topView());
    page->execute("MODE2D");
    run("cad.draw.sphere((10,10,10), 2)\ncad.ops.execute('VTOP')");
    EXPECT_TRUE(page->spatialMode());
    EXPECT_TRUE(page->topView());
}

/// 验证切换模式和失去焦点时会取消未完成的移动。
TEST(Workspace, DraftingModeChangesAndFocusLossCancelPendingMoves)
{
    Canvas page(std::make_unique<occt::Document>(), "交互边界");
    page.setAttribute(Qt::WA_DontShowOnScreen);
    page.resize(900, 600);
    page.show();
    QApplication::processEvents();
    page.execute("RECT 0,0 120,80");
    page.execute("ZOOM_EXTENTS");
    const auto ratio = page.devicePixelRatioF();
    const auto edge = (page.view.project({60, 0}) / ratio).toPoint();
    QTest::mouseClick(&page, Qt::LeftButton, Qt::NoModifier, edge);
    ASSERT_EQ(page.session.selection().size(), 1u);
    page.execute("EXTRUDE 10");
    ASSERT_TRUE(page.spatialMode());
    ASSERT_EQ(page.session.model().entities.size(), 2u);
    const auto revision = page.session.revision();
    const auto selection = page.session.selection();
    const auto center = page.rect().center();
    const auto end = center + QPoint(30, 15);
    // 模拟按住左键并移动指针，启动画布拖动手势。
    auto start = [&]
    {
        QTest::mousePress(&page, Qt::LeftButton, Qt::NoModifier, center);
        movePointer(&page, end);
    };
    // 模拟释放左键，并核对图纸版本与选集符合拖动用例的预期。
    auto release = [&]
    {
        QTest::mouseRelease(&page, Qt::LeftButton, Qt::NoModifier, end);
        EXPECT_EQ(page.session.selection(), selection);
        EXPECT_EQ(page.session.revision(), revision);
    };
    start();
    QFocusEvent focus(QEvent::FocusOut);
    QApplication::sendEvent(&page, &focus);
    release();
    start();
    QTest::mouseClick(&page, Qt::RightButton, Qt::NoModifier, end);
    release();
    start();
    page.execute("MODE2D");
    release();
    EXPECT_EQ((page.view.project({60, 0}) / ratio).toPoint(), edge);
    page.execute("MODE3D");
    const auto frame = page.grab().toImage();
    QTest::mousePress(&page, Qt::LeftButton, Qt::AltModifier, center);
    movePointer(&page, end, Qt::LeftButton, Qt::AltModifier);
    EXPECT_NE(page.grab().toImage(), frame);
    QTest::mouseRelease(&page, Qt::LeftButton, Qt::AltModifier, end);
    EXPECT_TRUE(page.ready());
    EXPECT_EQ(page.session.revision(), revision);
}

/// 验证标准视角和紧凑窗口下的三维轴柄。
TEST(Workspace, DraftingAxisHandlesAtStandardViewsAndCompactWidth)
{
    Canvas page(std::make_unique<occt::Document>(), "标准视图");
    page.setAttribute(Qt::WA_DontShowOnScreen);
    page.resize(360, 290);
    page.show();
    QApplication::processEvents();
    page.execute("BOX 0,0,0 30 30 30");
    auto *mode = page.findChild<QToolButton *>("mode3d");
    ASSERT_TRUE(mode);
    EXPECT_TRUE(mode->isVisible() && mode->isChecked());
    EXPECT_EQ(mode->text(), "三维建模");
    EXPECT_LT(mode->parentWidget()->geometry().right(), page.width());
    const auto id = *page.session.selection().begin();
    // 读取被拖动实体当前的包围盒中心。
    const auto center = [&] { return std::get<SolidInfo>(page.session.model().entities.at(id).geometry).extents->center(); };
    const auto ratio = page.devicePixelRatioF();
    for (auto direction : {"VTOP", "VFRONT", "VRIGHT"})
    {
        page.execute(direction);
        const auto start = (page.view.project(center()) / ratio).toPoint() + QPoint(54, 0);
        const auto old = center();
        drag(&page, start, start + QPoint(20, 28));
        const auto delta = 20 * ratio / page.view.framing().scale;
        const bool right = QString(direction) == "VRIGHT";
        EXPECT_NEAR(center().x, old.x + (right ? 0 : delta), 1e-5);
        EXPECT_NEAR(center().y, old.y + (right ? delta : 0), 1e-5);
        EXPECT_NEAR(center().z, old.z, 1e-5);
        page.execute("UNDO");
    }
    page.execute("VTOP");
    const auto revision = page.session.revision();
    const auto start = (page.view.project(center()) / ratio).toPoint() + QPoint(54, 0);
    drag(&page, start, start + QPoint(0, 32));
    EXPECT_EQ(page.session.revision(), revision);
    page.resize(250, 180);
    QApplication::processEvents();
    EXPECT_TRUE(mode->isVisible());
    EXPECT_LT(mode->parentWidget()->geometry().right(), page.width());
}
} // namespace agentcad
