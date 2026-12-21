#include "ui/view_cube.h"
#include <QGuiApplication>
#include <gtest/gtest.h>

namespace agentcad::ui
{
namespace
{
const QSize canvas(640, 480);
const QPointF center(canvas.width() - 72, 63);
} // namespace

/// 验证立方体可见面跟随相机，并以逻辑像素拾取。
TEST(ViewCube, VisibleFacesFollowCameraAndUseLogicalCoordinates)
{
    const ViewCube iso(canvas, ViewAngles::isometric());
    EXPECT_EQ(iso.commandAt(center + QPointF(0, -24)), "VTOP");
    EXPECT_EQ(iso.commandAt(center + QPointF(-23, 13)), "VFRONT");
    EXPECT_EQ(iso.commandAt(center + QPointF(23, 13)), "VRIGHT");
    EXPECT_EQ(iso.commandAt(center + QPointF(-25, 69)), "VISO");
    EXPECT_EQ(iso.commandAt(center + QPointF(25, 69)), "VTOP");
    EXPECT_TRUE(iso.commandAt({0, 0}).isEmpty());
    EXPECT_TRUE(iso.commandAt(center + QPointF(50, -42)).isEmpty());
    EXPECT_EQ(ViewCube(canvas, {}).commandAt(center), "VTOP");
    EXPECT_EQ(ViewCube(canvas, {0, 0}).commandAt(center), "VFRONT");
    EXPECT_EQ(ViewCube(canvas, {pi / 2, 0}).commandAt(center), "VRIGHT");
    EXPECT_EQ(ViewCube(canvas, {pi, 0}).commandAt(center), "VBACK");
    EXPECT_EQ(ViewCube(canvas, {-pi / 2, 0}).commandAt(center), "VLEFT");
    EXPECT_EQ(ViewCube(canvas, {0, -pi / 2}).commandAt(center), "VBOTTOM");
    EXPECT_TRUE(ViewCube({250, 180}, {}).commandAt({178, 63}).isEmpty());
}

/// 验证高 DPI 下立方体绘图位置与命中区域一致。
TEST(ViewCube, PaintAndHitTestAgreeAtHighDpi)
{
    const ViewCube cube(canvas, ViewAngles::isometric());
    const auto hover = center + QPointF(23, 13);
    for (qreal scale : {1.0, 1.5, 2.0})
    {
        QImage image(canvas * scale, QImage::Format_ARGB32_Premultiplied);
        image.setDevicePixelRatio(scale);
        image.fill(QColor("#18212d"));
        QPainter painter(&image);
        cube.paint(painter, hover);
        painter.end();
        const auto sample = hover + QPointF(10, 0);
        EXPECT_EQ(cube.commandAt(sample), "VRIGHT");
        EXPECT_EQ(image.pixelColor((sample * scale).toPoint()), QColor("#087c9d"));
        EXPECT_EQ(image.pixelColor(QPoint(30, 30)), QColor("#18212d"));
        if (scale == 2)
            ASSERT_TRUE(image.copy(QRect(2 * (canvas.width() - 144), 0, 288, 356)).save("orientation.png"));
    }
}
} // namespace agentcad::ui

/// 初始化 Qt 和 GoogleTest，并运行立方体测试。
/// @param argc 命令行参数数量。
/// @param argv 命令行参数数组。
int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
