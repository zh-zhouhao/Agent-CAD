#include <QLineF>
#include <gtest/gtest.h>
#include <pythonoda/oda/viewport.h>

namespace pythonoda::oda
{
TEST(OdaViewport, OrbitsAndZoomsWithoutIntersectingDrawingPlane)
{
    Runtime runtime;
    auto doc = Drawing::create(runtime);
    const auto id = doc->apply({AddSolid{Box{{}, 40, 20, 10}, L"0"}}).front();
    Viewport view(*doc);
    view.resize(800, 600);
    for (auto angle : {ViewAngles::isometric(), ViewAngles{0, 0}, ViewAngles{pi / 2, 0}})
    {
        view.orient(angle);
        view.fit();
        ASSERT_FALSE(view.render().isNull());
        Point3d corner{40, 0, 10};
        const auto pixel = view.project(corner);
        EXPECT_GT(QLineF(pixel, view.project({40, 0, 0})).length(), 1);
        view.zoomAt(pixel, 1.2);
        EXPECT_LT(QLineF(pixel, view.project(corner)).length(), 1e-4);
        ASSERT_FALSE(view.render().isNull());
        EXPECT_EQ(view.select(pixel.toPoint() - QPoint(5, 5), pixel.toPoint() + QPoint(5, 5), true), std::vector<Handle>{id});
    }
    view.orient({});
    EXPECT_LT(QLineF(view.project({0, 0, 0}), view.project({0, 0, 10})).length(), 1e-5);
}

TEST(OdaViewport, RendersProjectsAndPicksAcrossPanAndZoom)
{
    Runtime runtime;
    const auto doc = Drawing::create(runtime);
    const auto handles = doc->apply({AddLine{{{0, 0}, {120, 0}}, L"0"}, AddCircle{{{60, 30}, 12}, L"0"}});
    Viewport view(*doc);
    view.resize(800, 500);
    view.fit();
    const auto image = view.render();
    ASSERT_EQ(image.size(), QSize(800, 500));
    ASSERT_TRUE(image.save("viewport.png"));
    const auto edge = view.project({72, 30});
    const auto world = view.onPlane(edge);
    EXPECT_NEAR(world.x, 72, 1e-7);
    EXPECT_NEAR(world.y, 30, 1e-7);
    auto pick = [&](QPointF p)
    {
        auto pos = p.toPoint();
        auto found = view.select(pos - QPoint(4, 4), pos + QPoint(4, 4), true);
        EXPECT_EQ(found, std::vector<Handle>{handles[1]}) << pos.x() << "," << pos.y();
    };
    // 投影和选择同时正确还不足以证明位图方向正确，额外在对应窗口像素内确认有图元。
    bool visible = false;
    for (int dy = -3; dy <= 3; ++dy)
        for (int dx = -3; dx <= 3; ++dx)
            visible |= image.pixel(edge.toPoint() + QPoint(dx, dy)) != image.pixel(0, 0);
    EXPECT_TRUE(visible);
    pick(edge);
    view.zoomAt(edge, 1.25);
    view.pan({-30, 26});
    const auto changed = view.render();
    EXPECT_FALSE(changed == image);
    const auto now = view.project({72, 30});
    EXPECT_NEAR(now.x(), edge.x() - 30, 1e-4);
    EXPECT_NEAR(now.y(), edge.y() + 26, 1e-4);
    pick(now);
    doc->apply({AddCircle{{{55, 30}, 3}, L"0"}});
    EXPECT_FALSE(changed == view.render());
    ASSERT_TRUE(doc->undo());
    EXPECT_TRUE(changed == view.render());
}
} // namespace pythonoda::oda
