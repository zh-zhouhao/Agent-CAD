#include <gtest/gtest.h>
#include <agentcad/core/snap_index.h>

namespace agentcad
{
namespace
{
/// 构造捕捉测试使用的线段快照。
ModelSnapshot scene()
{
    ModelSnapshot model;
    model.layers[L"0"] = {};
    return model;
}

/// 验证有限线段交点、垂足和图层可见性。
TEST(SnapIndex, FiniteSegmentsAndFootRespectVisibility)
{
    auto m = scene();
    m.entities[1] = {L"0", Line{{-4, 2}, {12, 2}}};
    m.entities[2] = {L"0", Line{{0, -1}, {6, 5}}};
    m.entities[3] = {L"0", Line{{8, 3}, {8, 6}}};
    SnapIndex index(m);
    // 进行一次捕捉查询并验证命中的种类。
    // 参数 p 为指针模型位置，k 为预期捕捉类型，b 为可选基点。
    auto check = [&](Point3d p, SnapKind k, std::optional<Point3d> b = {})
    {
        auto result = index.nearest(p, 0.01, b);
        ASSERT_TRUE(result);
        EXPECT_EQ(result->kind, k);
    };
    check({3, 2}, SnapKind::Intersection);
    check({4, 2}, SnapKind::Midpoint);
    check({8, 3}, SnapKind::Endpoint);
    check({6, 2}, SnapKind::Perpendicular, Point3d{6, 9});
    EXPECT_FALSE(index.nearest({8, 2}, 0.1));
    EXPECT_FALSE(index.nearest({14, 2}, 0.1, Point3d{14, 6}));
    EXPECT_THROW(index.nearest({0, 0}, 0), std::invalid_argument);
    m.layers[L"0"].locked = true;
    EXPECT_TRUE(SnapIndex(m).nearest({8, 3}, 0.01));
    m.layers[L"0"].off = true;
    EXPECT_FALSE(SnapIndex(m).nearest({8, 3}, 0.01));
}

/// 验证圆形交点必须处于实际圆弧范围。
TEST(SnapIndex, CircularCrossingsAreClippedToArcSweep)
{
    auto m = scene();
    m.entities[1] = {L"0", Arc{{0, 0}, 5, 0, pi}};
    m.entities[2] = {L"0", Circle{{6, 0}, 5}};
    m.entities[3] = {L"0", Line{{-3, -8}, {-3, 9}}};
    SnapIndex index(m);
    for (double x : {-3.0, 3.0})
    {
        auto top = index.nearest({x, 4}, 0.1);
        ASSERT_TRUE(top);
        EXPECT_EQ(top->kind, SnapKind::Intersection);
        EXPECT_FALSE(index.nearest({x, -4}, 0.1));
    }
    EXPECT_EQ(index.nearest({6, 0}, 0.1).value().kind, SnapKind::Center);
    EXPECT_EQ(index.nearest({11, 0}, 0.1).value().kind, SnapKind::Quadrant);
    EXPECT_EQ(index.nearest({0, 5}, 0.1).value().kind, SnapKind::Midpoint);
    EXPECT_EQ(index.nearest({4, 3}, 0.1, Point3d{8, 6}).value().kind, SnapKind::Perpendicular);
}

/// 验证闭合多段线和正交捕捉采用模型坐标。
TEST(SnapIndex, ClosedPathAndOrthoUseModelCoordinates)
{
    auto m = scene();
    m.entities[1] = {L"0", rectangle({1e8, 10}, {1e8 + 10, 20})};
    EXPECT_EQ(SnapIndex(m).nearest({1e8, 15}, 0.001).value().kind, SnapKind::Midpoint);
    EXPECT_EQ(orthogonal({1, 2}, {8, 3}).y, 2);
    EXPECT_EQ(orthogonal({1, 2}, {3, 8}).x, 1);
    EXPECT_THROW(orthogonal({1, 2}, {3, 8, 1}), std::invalid_argument);
}
} // namespace
} // namespace agentcad
