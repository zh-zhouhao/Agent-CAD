#include "workspace/workspace.h"
#include <QApplication>
#include <QMouseEvent>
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
} // namespace agentcad
