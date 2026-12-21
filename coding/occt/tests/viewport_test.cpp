#include <QFile>
#include <QLineF>
#include <QTemporaryDir>
#include <agentcad/occt/viewport.h>
#include <gtest/gtest.h>

namespace agentcad::occt
{
TEST(OcctViewport, PublishesEditsToAllViewsOnlyAfterCommit)
{
    Document doc;
    Viewport first(doc), second(doc);
    first.resize(800, 500);
    second.resize(800, 500);
    const auto blank = first.render();
    ASSERT_FALSE(blank.isNull());
    auto draw = [&]
    {
        doc.apply({AddCircle{{{50, 35}, 10}, L"0"}});
        EXPECT_EQ(doc.snapshot().entities.size(), 1u);
        EXPECT_EQ(first.render(), blank);
        EXPECT_EQ(second.render(), blank);
        EXPECT_TRUE(first.select({0, 0}, {799, 499}, true).empty());
    };
    auto abort = [&]
    {
        draw();
        throw std::runtime_error("取消绘制");
    };
    EXPECT_THROW(doc.atomic(abort), std::runtime_error);
    EXPECT_TRUE(doc.snapshot().entities.empty());
    EXPECT_EQ(second.render(), blank);
    EXPECT_FALSE(doc.undo());
    ASSERT_TRUE(doc.atomic(draw));
    const auto committed = first.render();
    EXPECT_NE(committed, blank);
    EXPECT_EQ(second.render(), committed);
    EXPECT_EQ(second.select({0, 0}, {799, 499}, true).size(), 1u);
    ASSERT_TRUE(doc.undo());
    EXPECT_EQ(first.render(), blank);
    ASSERT_TRUE(doc.redo());
    EXPECT_EQ(second.render(), committed);
}

TEST(OcctViewport, RetainsLastSceneWithoutKeepingSourceLocked)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const auto file = dir.filePath("独立视口.agcad");
    Document original;
    original.apply({AddSolid{Box{{}, 20, 30, 10}, L"0"}});
    original.saveCopy(file.toStdWString());
    auto loaded = Document::open(file.toStdWString());
    Viewport view(*loaded);
    view.resize(600, 400);
    view.fit();
    const auto before = view.render();
    ASSERT_FALSE(before.isNull());
    QFile source(file);
    EXPECT_FALSE(source.open(QIODevice::ReadWrite));
    loaded.reset();
    ASSERT_TRUE(source.open(QIODevice::ReadWrite));
    source.close();
    view.orient({}); // 强制重新投影，确保渲染不依赖已经销毁的文档。
    EXPECT_EQ(view.render(), before);
}

TEST(OcctViewport, OrbitsAndZoomsWithoutIntersectingDrawingPlane)
{
    auto doc = std::make_unique<Document>();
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

TEST(OcctViewport, MapsDisplacementsAndRestoresFramingAcrossOrbit)
{
    Document doc;
    Viewport view(doc);
    view.resize(1500, 900);
    view.pan({40, 21});
    const auto frame = view.framing();
    const auto origin = view.project({});
    const QPointF motion(120, -45);
    for (auto angle : {ViewAngles{}, ViewAngles::isometric(), ViewAngles{0, 0}, ViewAngles{pi / 2, 0}})
    {
        view.orient(angle);
        view.zoomAt({250, 410}, 1.25);
        const auto delta = view.screenDisplacement(motion);
        EXPECT_LT(QLineF(view.projectVector(delta), motion).length(), 1e-9);
        EXPECT_LT(QLineF(view.project({delta.x, delta.y, delta.z}) - view.project({}), motion).length(), 1e-9);
    }
    view.orient({});
    view.restore(frame);
    EXPECT_EQ(view.project({}), origin);
    EXPECT_THROW(view.restore({{}, 0}), std::invalid_argument);
}

TEST(OcctViewport, OrbitKeepsCombinedPivotAndRestoresFrontSurfacePicking)
{
    Document doc;
    const auto ids = doc.apply({AddSolid{Box{{}, 20, 20, 10}, L"0"}, AddSolid{Box{{0, 0, 50}, 20, 20, 10}, L"0"}});
    Viewport view(doc);
    view.resize(1500, 900);
    view.setShaded(true);
    view.fit();
    EXPECT_NEAR(view.framing().target.z, 30, 1e-5);
    const auto image = view.render();
    ASSERT_EQ(view.surfaceAt({750, 450}), ids.back());
    EXPECT_FALSE(view.outline(ids.back()).isEmpty());
    view.orient({0, -pi / 2});
    const auto preview = view.renderOrbitPreview();
    EXPECT_EQ(preview.size(), QSize(900, 540));
    EXPECT_NE(preview.pixel(450, 270), preview.pixel(0, 0));
    EXPECT_EQ(view.render().size(), image.size());
    ASSERT_EQ(view.surfaceAt({750, 450}), ids.front());
    EXPECT_FALSE(view.surfaceAt({-1, -1}));
    view.orient({});
    EXPECT_EQ(view.render(), image);
}

TEST(OcctViewport, RendersProjectsAndPicksAcrossPanAndZoom)
{
    const auto doc = std::make_unique<Document>();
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
} // namespace agentcad::occt
