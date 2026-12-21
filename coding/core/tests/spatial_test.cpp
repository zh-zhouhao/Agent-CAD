#include <cmath>
#include <gtest/gtest.h>
#include <limits>
#include <agentcad/core/model_snapshot.h>

namespace agentcad
{
/// 验证基本实体的世界坐标定位与包围盒。
TEST(Spatial, WorldPlacement)
{
    auto box = bounds(Box{{-5, 2, -3}, 10, 8, 6});
    EXPECT_DOUBLE_EQ(box.center().x, 0);
    EXPECT_DOUBLE_EQ(box.center().y, 6);
    EXPECT_DOUBLE_EQ(box.center().z, 0);
    auto c = bounds(Cylinder{{4, 8, -2}, 2, 20});
    EXPECT_DOUBLE_EQ(c.minimum.x, 2);
    EXPECT_DOUBLE_EQ(c.maximum.y, 10);
    EXPECT_DOUBLE_EQ(c.center().z, 8);
    EXPECT_DOUBLE_EQ(bounds(Sphere{{4, 3, 2}, 7}).minimum.z, -5);
    EXPECT_NO_THROW(validateExtrusion(-5));
}

/// 验证无效实体尺寸和坐标输入被拒绝。
TEST(Spatial, InvalidInputs)
{
    const double inf = std::numeric_limits<double>::infinity();
    EXPECT_THROW(bounds(Box{{}, 1, -2, 3}), std::invalid_argument);
    EXPECT_THROW(bounds(Sphere{{}, 1e-8}), std::invalid_argument);
    EXPECT_THROW(bounds(Cylinder{{inf, 0, 0}, 2, 3}), std::invalid_argument);
    EXPECT_THROW(bounds(Box{{1e24, 0, 0}, 1, 1, 1}), std::invalid_argument);
    EXPECT_THROW(validateExtrusion(0), std::invalid_argument);
    EXPECT_THROW(validateDisplacement({0, 0, inf}), std::invalid_argument);
    EXPECT_THROW(ViewAngles{}.orbit(inf, 0), std::invalid_argument);
}

/// 验证旋转单位轴遵循右手方向和有效性约束。
TEST(Spatial, RightHandRotationAxis)
{
    const auto axis = rotationAxis({3, 4, 7}, {3, 1, 11}, -45);
    EXPECT_DOUBLE_EQ(axis.y, -0.6);
    EXPECT_DOUBLE_EQ(axis.z, 0.8);
    EXPECT_THROW(rotationAxis({}, {}, 20), std::invalid_argument);
    EXPECT_THROW(rotationAxis({}, {0, 0, 1}, 360), std::invalid_argument);
    EXPECT_THROW(rotationAxis({}, {0, 0, 1}, std::numeric_limits<double>::quiet_NaN()), std::invalid_argument);
}

/// 验证极点和等轴测视角的相机向量。
TEST(Spatial, CameraAtPolesAndIsometric)
{
    const auto iso = ViewAngles::isometric();
    const auto eye = iso.eyeDirection();
    EXPECT_NEAR(eye.x, -eye.y, 1e-12);
    EXPECT_NEAR(eye.x, eye.z, 1e-12);
    EXPECT_EQ(ViewAngles{}.upDirection().y, 1);
    for (auto view : {ViewAngles{}, ViewAngles{0, 0}, ViewAngles{pi / 2, 0}, iso, iso.orbit(24, 3), iso.orbit(-30, -4)})
    {
        const auto d = view.eyeDirection(), u = view.upDirection();
        EXPECT_NEAR(std::hypot(d.x, d.y, d.z), 1, 1e-12);
        EXPECT_NEAR(std::hypot(u.x, u.y, u.z), 1, 1e-12);
        EXPECT_NEAR(d.x * u.x + d.y * u.y + d.z * u.z, 0, 1e-12);
    }
}

/// 验证实体快照往返比较能发现范围和体积差异。
TEST(Spatial, SolidRoundtripChecksBoundsAndVolume)
{
    ModelSnapshot model;
    auto &e = model.entities[42];
    e.geometry = SolidInfo{bounds(Box{{}, 2, 3, 4}), 24};
    EXPECT_FALSE(e.planar());
    EXPECT_EQ(e.type(), L"3DSOLID");
    auto copy = model;
    auto &solid = std::get<SolidInfo>(copy.entities[42].geometry);
    EXPECT_TRUE(firstDifference(model, copy).empty());
    solid.volume = 22;
    EXPECT_FALSE(firstDifference(model, copy).empty());
    solid.volume = 24;
    solid.extents->maximum.z = 5;
    EXPECT_FALSE(firstDifference(model, copy).empty());
}
} // namespace agentcad
