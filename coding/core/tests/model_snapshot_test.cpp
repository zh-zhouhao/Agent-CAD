#include <gtest/gtest.h>
#include <pythonoda/core/model_snapshot.h>

namespace pythonoda
{
TEST(ModelSnapshot, UsesTheSameFullWidthHandlesInPropertiesAndDiagnostics)
{
    EXPECT_EQ(formatHandle(0), "0");
    EXPECT_EQ(formatHandle(0x6c), "6C");
    constexpr Handle id = 0xfedcba9876543210ULL;
    EXPECT_EQ(formatHandle(id), "FEDCBA9876543210");
    ModelSnapshot expected;
    expected.entities[id] = {L"Line", L"0", Line{{0, 0, 0}, {1, 0, 0}}};
    auto actual = expected;
    std::get<Line>(actual.entities.at(id).geometry).end.x = 2;
    EXPECT_EQ(firstDifference(expected, actual), "Geometry changed for entity 0xFEDCBA9876543210");
}

TEST(ModelSnapshot, ReportsChangesToSpatialAndLayerData)
{
    ModelSnapshot original;
    original.layers[L"零件"] = {};
    original.entities[42] = {L"Circle", L"零件", Circle{{1, 2, 20}, 5, {0, 1, 0}}};
    original.entities[73] = {L"Line", L"零件", Line{{1, 2, 3}, {0, 4, 5}}};
    auto copy = original;
    EXPECT_TRUE(firstDifference(original, copy).empty());
    std::get<Circle>(copy.entities.at(42).geometry).center.z = 0;
    EXPECT_FALSE(firstDifference(original, copy).empty());
    copy = original;
    std::get<Circle>(copy.entities.at(42).geometry).normal = {0, 0, 1};
    EXPECT_FALSE(firstDifference(original, copy).empty());
    copy = original;
    std::get<Line>(copy.entities.at(73).geometry).end.z = 0;
    EXPECT_FALSE(firstDifference(original, copy).empty());
    copy = original;
    copy.layers.at(L"零件").locked = true;
    EXPECT_FALSE(firstDifference(original, copy).empty());
    copy = original;
    copy.entities.at(73).layer = L"0";
    EXPECT_FALSE(firstDifference(original, copy).empty());
    copy = original;
    copy.entities[98] = copy.entities.at(42);
    copy.entities.erase(42);
    EXPECT_FALSE(firstDifference(original, copy).empty());
}
} // namespace pythonoda
