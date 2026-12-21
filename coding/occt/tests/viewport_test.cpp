#include <QFile>
#include <QLineF>
#include <QTemporaryDir>
#include <agentcad/occt/viewport.h>
#include <gtest/gtest.h>

namespace agentcad::occt
{
/// 子形状查询必须区分可见表面、通孔、背面和临时隐藏的遮挡物。
TEST(OcctViewport, InspectsVisibleTopologyWithPixelTolerance)
{
    Document doc;
    const auto ids = doc.apply({AddSolid{Box{{0, 0, 0}, 20, 10, 5}, L"0"}, AddSolid{Cylinder{{10, 5, -1}, 2, 7}, L"0"}});
    doc.apply({CombineSolids{ids[0], ids[1], BooleanKind::Subtract}});
    Viewport view(doc);
    view.resize(800, 500);
    view.fit();
    view.setShaded(true);
    ASSERT_FALSE(view.render().isNull());
    auto pixel = [&](Point3d p) { return view.project(p).toPoint(); };
    EXPECT_FALSE(view.inspectAt(pixel({10, 5, 5}), PickKind::Face, 7));
    EXPECT_FALSE(view.inspectAt({3, 3}, PickKind::Vertex, 7));
    EXPECT_FALSE(view.inspectAt(pixel({5, 5, 5}), PickKind::Edge, 7));
    auto face = view.inspectAt(pixel({5, 5, 5}), PickKind::Face, 7);
    ASSERT_TRUE(face && face->area && face->normal);
    EXPECT_EQ(face->owner, ids[0]);
    EXPECT_GT(face->index, 0);
    EXPECT_NEAR(*face->area, 200 - 4 * pi, 1e-6);
    EXPECT_NEAR(face->normal->z, 1, 1e-7);
    EXPECT_NEAR(face->point.z, 5, 1e-7);
    auto edge = view.inspectAt(pixel({10, 7, 5}) + QPoint(0, 2), PickKind::Edge, 7);
    ASSERT_TRUE(edge && edge->length && edge->radius);
    EXPECT_NEAR(*edge->length, 4 * pi, 1e-6);
    EXPECT_NEAR(*edge->radius, 2, 1e-6);
    EXPECT_NEAR(edge->point.z, 5, 1e-7);
    EXPECT_GT(edge->edgePreview.size(), 8u);
    auto vertex = view.inspectAt(pixel({20, 10, 5}) + QPoint(2, -2), PickKind::Vertex, 7);
    ASSERT_TRUE(vertex);
    EXPECT_NEAR(vertex->point.x, 20, 1e-7);
    EXPECT_NEAR(vertex->point.y, 10, 1e-7);
    EXPECT_NEAR(vertex->point.z, 5, 1e-7);
    const auto cover = doc.apply({AddSolid{Box{{0, 0, 8}, 20, 10, 2}, L"0"}}).front();
    ASSERT_FALSE(view.render().isNull());
    face = view.inspectAt(pixel({5, 5, 5}), PickKind::Face, 7);
    ASSERT_TRUE(face);
    EXPECT_EQ(face->owner, cover);
    EXPECT_FALSE(view.inspectAt(pixel({10, 7, 5}), PickKind::Edge, 7));
    view.setHiddenObjects({cover});
    ASSERT_FALSE(view.render().isNull());
    EXPECT_FALSE(view.inspectAt(pixel({10, 5, 5}), PickKind::Face, 7));
    view.orient({0, 0});
    view.fit();
    ASSERT_FALSE(view.render().isNull());
    face = view.inspectAt(pixel({8, 0, 3}), PickKind::Face, 7);
    ASSERT_TRUE(face && face->area && face->normal);
    EXPECT_NEAR(*face->area, 100, 1e-6);
    EXPECT_NEAR(face->normal->y, -1, 1e-7);
}

/// 验证编辑提交前，所有视口继续绘制和拾取旧场景。
TEST(OcctViewport, PublishesEditsToAllViewsOnlyAfterCommit)
{
    Document doc;
    Viewport first(doc), second(doc);
    first.resize(800, 500);
    second.resize(800, 500);
    const auto blank = first.render();
    ASSERT_FALSE(blank.isNull());
    // 事务内的读取立即看见新对象，两个视口仍应显示和拾取上一份已提交场景。
    // 在事务内画圆并验证模型可见编辑，而现有视口仍显示事务开始时的场景。
    auto draw = [&]
    {
        doc.apply({AddCircle{{{50, 35}, 10}, L"0"}});
        EXPECT_EQ(doc.snapshot().entities.size(), 1u);
        EXPECT_EQ(first.render(), blank);
        EXPECT_EQ(second.render(), blank);
        EXPECT_TRUE(first.select({0, 0}, {799, 499}, true).empty());
    };
    // 画圆后主动抛出异常，触发测试中的文档回滚。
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

/// 临时隐藏必须同步清除遮挡、预览与命中缓冲，且不影响同一图纸的其他相机。
TEST(OcctViewport, FiltersOcclusionAndPickingPerViewport)
{
    Document doc;
    const auto ids =
        doc.apply({AddSolid{Box{{0, 0, 0}, 20, 20, 5}, L"0"}, AddSolid{Box{{-5, -5, 10}, 30, 30, 5}, L"0"}, AddCircle{{{100, 100}, 4}, L"0"}});
    Viewport view(doc), other(doc);
    for (auto *v : {&view, &other})
    {
        v->resize(600, 400);
        v->setShaded(true);
        v->fitSelection({ids[0]});
        ASSERT_FALSE(v->render().isNull());
        EXPECT_EQ(v->surfaceAt({300, 200}), ids[1]);
    }
    const auto before = view.framing().scale;
    view.setHiddenObjects({ids[1], ids[2]});
    // 上一帧失效后，包含左上角原点的矩形也必须返回空命中。
    EXPECT_FALSE(view.surfaceAt({0, 0}));
    EXPECT_FALSE(view.inspectAt({0, 0}, PickKind::Vertex, 7));
    EXPECT_FALSE(view.surfaceAt({300, 200}));
    EXPECT_FALSE(view.render().isNull());
    EXPECT_EQ(view.surfaceAt({300, 200}), ids[0]);
    EXPECT_EQ(other.surfaceAt({300, 200}), ids[1]);
    EXPECT_TRUE(other.hiddenObjects().empty());
    EXPECT_TRUE(view.outline(ids[1]).isEmpty());
    EXPECT_TRUE(view.outline(ids[2]).isEmpty());
    EXPECT_FALSE(view.outline(ids[0]).isEmpty());
    EXPECT_EQ(view.select({0, 0}, {599, 399}, true), std::vector<Handle>{ids[0]});
    EXPECT_THROW(view.fitSelection({ids[1]}), std::invalid_argument);
    EXPECT_DOUBLE_EQ(before, view.framing().scale);
    view.fit();
    EXPECT_NEAR(before, view.framing().scale, 1e-6);
    view.setHiddenObjects({ids[0], ids[1], ids[2]});
    const auto preview = view.renderOrbitPreview();
    EXPECT_EQ(preview.pixel(300, 200), preview.pixel(0, 0));
    EXPECT_TRUE(view.select({0, 0}, {599, 399}, true).empty());
    view.setHiddenObjects({});
    EXPECT_FALSE(view.render().isNull());
    EXPECT_EQ(view.surfaceAt({300, 200}), ids[1]);
    view.fit();
    EXPECT_LT(view.framing().scale, before / 2);
    EXPECT_EQ(doc.snapshot().entities.size(), 3u);
}

/// 验证关闭文档后，视口仍能绘制最后场景且原文件解除保护。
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

/// 验证视口环绕和缩放不依赖与绘图平面相交。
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

/// 验证环绕后的屏幕位移换算与相机取景恢复。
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

/// 验证环绕保持统一转轴中心，释放后恢复前表面拾取。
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

/// 验证平移和缩放前后，渲染、投影和拾取坐标一致。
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
    // 在投影位置附近执行框选并断言命中预期的图元。
    // 参数 p 为屏幕上的拾取位置。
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
