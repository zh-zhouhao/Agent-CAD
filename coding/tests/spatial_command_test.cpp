#include "protocol.h"
#include <gtest/gtest.h>
#include <pythonoda/commands/input.h>

namespace pythonoda
{
using namespace oda;

TEST(SpatialCommand, CoordinatesAndSelection)
{
    EXPECT_THROW(input::point("1,2,3"), std::invalid_argument);
    EXPECT_EQ(input::spatialPoint("1,2,-3").z, -3);
    EXPECT_THROW(input::modeling({"BOX", "1,2,3", "5", "-3", "4"}, {}, L"0"), std::invalid_argument);
    EXPECT_THROW(input::modeling({"EXTRUDE", "2"}, {1, 2}, L"0"), std::invalid_argument);
    EXPECT_THROW(input::modeling({"SUBTRACT", "A", "a"}, {}, L"0"), std::invalid_argument);
    EXPECT_THROW(input::modeling({"SUBTRACT", "1", "-1"}, {}, L"0"), std::invalid_argument);
    EXPECT_FALSE(input::modeling({"LINE", "0,0", "1,1"}, {}, L"0"));
    auto turn = input::modeling({"ROTATE3D", "2,0,1", "3,0,1", "90"}, {99}, L"0");
    ASSERT_TRUE(turn.has_value());
    auto bytes = ipc::pack(*turn);
    auto command = std::get<RotateSolid>(ipc::Reader(bytes).get<Edit>());
    EXPECT_EQ(command.handle, 99u);
    EXPECT_EQ(command.second.z, 1);
    EXPECT_EQ(command.degrees, 90);
    EXPECT_EQ(input::viewPreset("VRIGHT")->eyeDirection().x, 1);
    EXPECT_EQ(input::viewPreset("VFRONT")->eyeDirection().y, -1);
}

TEST(SpatialCommand, RequestsKeepOperandOrderAnd64BitHandles)
{
    const Handle big = 0xFEDCBA9876543210ULL;
    std::vector<Edit> edits;
    for (const QString &line : QStringList{"box 1,2,3 4 5 6", "CYLINDER 4,5,6 7 8", "SPHERE 8,9 3", "EXTRUDE -12", "SUBTRACT FEDCBA9876543210 A",
                                           "UNION A B", "INTERSECT B A"})
        edits.push_back(input::modeling(line.split(' '), {big}, L"零件").value());
    auto bytes = ipc::pack(edits, *input::viewPreset("VISO"), true);
    ipc::Reader reader(bytes);
    auto result = reader.get<std::vector<Edit>>();
    ASSERT_EQ(result.size(), 7u);
    EXPECT_EQ(std::get<Box>(std::get<AddSolid>(result[0]).shape).corner.z, 3);
    EXPECT_EQ(std::get<Cylinder>(std::get<AddSolid>(result[1]).shape).height, 8);
    EXPECT_EQ(std::get<Sphere>(std::get<AddSolid>(result[2]).shape).center.z, 0);
    EXPECT_EQ(std::get<ExtrudeProfile>(result[3]).profile, big);
    EXPECT_EQ(std::get<ExtrudeProfile>(result[3]).height, -12);
    EXPECT_EQ(std::get<ExtrudeProfile>(result[3]).layer, L"零件");
    EXPECT_EQ(std::get<CombineSolids>(result[4]).target, big);
    EXPECT_EQ(std::get<CombineSolids>(result[4]).tool, 10u);
    EXPECT_EQ(std::get<CombineSolids>(result[4]).kind, BooleanKind::Subtract);
    EXPECT_EQ(std::get<CombineSolids>(result[5]).kind, BooleanKind::Unite);
    EXPECT_EQ(std::get<CombineSolids>(result[6]).kind, BooleanKind::Intersect);
    EXPECT_EQ(reader.get<ViewAngles>().elevation, ViewAngles::isometric().elevation);
    EXPECT_TRUE(reader.get<bool>());
}

TEST(SpatialCommand, OptionalMeasurementsAndTruncatedPacket)
{
    ModelSnapshot snapshot;
    snapshot.entities[3].geometry = SolidInfo{bounds(Box{{}, 2, 4, 6}), 48};
    snapshot.entities[4].geometry = SolidInfo{};
    auto data = ipc::pack(snapshot);
    EXPECT_TRUE(firstDifference(snapshot, ipc::Reader(data).get<ModelSnapshot>()).empty());
    data.chop(9);
    EXPECT_THROW(ipc::Reader(data).get<ModelSnapshot>(), std::runtime_error);
}
} // namespace pythonoda
