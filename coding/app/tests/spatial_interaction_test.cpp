#include "workspace/workspace.h"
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
void movePointer(Canvas *page, QPoint pixel, Qt::MouseButton button = Qt::LeftButton, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
{
    // 无头回归不移动用户的系统光标，直接向 QWidget 发送与实际手势一致的移动事件。
    QMouseEvent event(QEvent::MouseMove, pixel, Qt::NoButton, button, modifiers);
    QApplication::sendEvent(page, &event);
}

void drag(Canvas *page, QPoint start, QPoint end, Qt::MouseButton button = Qt::LeftButton, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
{
    QTest::mousePress(page, button, modifiers, start);
    movePointer(page, end, button, modifiers);
    QTest::mouseRelease(page, button, modifiers, end);
}
} // namespace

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
    const auto cube = QPoint(page->width() - 72, 39);
    drag(page, cube, cube + QPoint(-63, 25));
    EXPECT_NE(page->orientation().azimuth, first.azimuth);
    const auto rotated = page->orientation();
    drag(page, center, center + QPoint(30, 6), Qt::LeftButton, Qt::AltModifier);
    EXPECT_NE(rotated.azimuth, page->orientation().azimuth);
    drag(page, center, center + QPoint(-30, -6), Qt::MiddleButton, Qt::ShiftModifier);
    EXPECT_NEAR(rotated.azimuth, page->orientation().azimuth, 1e-10);
    drag(page, center, center + QPoint(19, 31), Qt::MiddleButton);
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
    auto center = [&](Handle id) { return std::get<SolidInfo>(session.model().entities.at(id).geometry).extents->center(); };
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

TEST(PythonHost, ConsoleOnlySwitchesModeAfterCommittingVisibleSolids)
{
    Workspace window;
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.resize(1200, 760);
    window.addDrawing();
    window.show();
    QApplication::processEvents();
    auto *page = window.current();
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
    auto start = [&]
    {
        QTest::mousePress(&page, Qt::LeftButton, Qt::NoModifier, center);
        movePointer(&page, end);
    };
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
    EXPECT_LT(mode->parentWidget()->geometry().right(), page.width() - 136);
    const auto id = *page.session.selection().begin();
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
