#include <gtest/gtest.h>
#include <limits>
#include <agentcad/core/geometry.h>

namespace agentcad
{
/// 验证有限 XY 数据可用且退化长度被拒绝。
TEST(PlanarGeometry, AcceptsFiniteXYAndRejectsDegenerateLengths)
{
    EXPECT_NO_THROW(validatePlanar(Line{{0, 0}, {3, 4}}));
    EXPECT_NO_THROW(validatePlanar(Circle{{-2, 1}, 1.25}));
    EXPECT_THROW(validatePlanar(Line{{2, 3}, {2, 3}}), std::invalid_argument);
    EXPECT_THROW(validatePlanar(Line{{0, 0}, {distanceTolerance, 0}}), std::invalid_argument);
    EXPECT_THROW(validatePlanar(Circle{{0, 0}, -1}), std::invalid_argument);
    EXPECT_THROW(validatePlanar(Circle{{0, 0}, distanceTolerance}), std::invalid_argument);
}

/// 验证二维编辑拒绝非零高程和倾斜法向。
TEST(PlanarGeometry, NeverProjectsHeightOrTiltDuringEdit)
{
    EXPECT_THROW(validatePlanar(Line{{0, 0, 1e-14}, {3, 4}}), std::invalid_argument);
    EXPECT_THROW(validatePlanar(Circle{{0, 0, 20}, 5}), std::invalid_argument);
    EXPECT_THROW(validatePlanar(Circle{{0, 0}, 5, {0, 1, 0}}), std::invalid_argument);
    EXPECT_THROW(validatePlanar(Line{{0, 0}, {3, 4}, {0, 0, -1}}), std::invalid_argument);
}

/// 验证非有限坐标及数值溢出会被拒绝。
TEST(PlanarGeometry, RejectsNonFiniteDataAndOverflow)
{
    using Limits = std::numeric_limits<double>;
    EXPECT_THROW(validatePlanar(Line{{Limits::quiet_NaN(), 0}, {1, 0}}), std::invalid_argument);
    EXPECT_THROW(validatePlanar(Line{{-Limits::max(), 0}, {Limits::max(), 0}}), std::invalid_argument);
    EXPECT_THROW(validatePlanar(Circle{{0, 0}, Limits::infinity()}), std::invalid_argument);
}
} // namespace agentcad
