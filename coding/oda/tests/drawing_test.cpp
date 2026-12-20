#include <QFile>
#include <QTemporaryDir>
#include <future>
#include <gtest/gtest.h>
#include <pythonoda/oda/drawing.h>
#include <pythonoda/storage/drawing_source.h>

namespace pythonoda::oda
{
namespace
{
const std::vector<Edit> drawingBatch{CreateLayer{L"轮廓"}, AddLine{{{0, 0}, {120, 0}}, L"轮廓"}, AddCircle{{{60, 30}, 12.5}, L"轮廓"}};

TEST(OdaDrawing, SolidModelingRoundtripAndRollback)
{
    Runtime runtime;
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const auto file = dir.filePath("空间零件" CAD_FILE_EXT).toStdWString();
    auto doc = Drawing::create(runtime);
    auto ids = doc->apply({CreateLayer{L"零件"}, AddSolid{Box{{1, 2, 3}, 40, 30, 10}, L"零件"}, AddSolid{Cylinder{{10, 10, 2}, 3, 12}, L"零件"},
                           AddSolid{Sphere{{60, 5, -1}, 4}, L"0"}});
    auto initial = doc->snapshot();
    auto solid = [&](Handle id) { return std::get<SolidInfo>(doc->snapshot().entities.at(id).geometry); };
    ASSERT_TRUE(solid(ids[1]).extents);
    ASSERT_TRUE(solid(ids[2]).extents && solid(ids[3]).extents);
    EXPECT_NEAR(solid(ids[1]).extents->minimum.x, 1, 1e-6);
    EXPECT_NEAR(solid(ids[2]).extents->minimum.z, 2, 1e-6);
    EXPECT_NEAR(solid(ids[3]).extents->maximum.z, 3, 1e-6);
    EXPECT_TRUE(doc->interferes(ids[1], ids[2]));
    EXPECT_FALSE(doc->interferes(ids[1], ids[3]));
    EXPECT_THROW((void)doc->interferes(ids[1], ids[1]), std::invalid_argument);
    EXPECT_THROW(doc->apply({CombineSolids{ids[1], ids[1], BooleanKind::Subtract}}), std::invalid_argument);
    EXPECT_THROW(doc->apply({CombineSolids{ids[1], ids[3], BooleanKind::Subtract}}), std::invalid_argument);
    EXPECT_TRUE(firstDifference(initial, doc->snapshot()).empty());
    EXPECT_EQ(doc->apply({CombineSolids{ids[1], ids[2], BooleanKind::Subtract}}).front(), ids[1]);
    EXPECT_EQ(doc->snapshot().entities.count(ids[2]), 0u);
    if (auto volume = solid(ids[1]).volume)
        EXPECT_NEAR(*volume, 12000 - 90 * pi, 1e-5);
    ASSERT_TRUE(doc->undo());
    EXPECT_EQ(firstDifference(initial, doc->snapshot()), "");
    EXPECT_TRUE(doc->interferes(ids[1], ids[2]));
    EXPECT_THROW(doc->apply({CombineSolids{ids[1], ids[3], BooleanKind::Subtract}}), std::invalid_argument);
    ASSERT_TRUE(doc->redo());
    auto cut = doc->snapshot();
    EXPECT_THROW(doc->atomic(
                     [&]
                     {
                         doc->apply({MoveEntity{ids[1], {1, 1, 1}}});
                         doc->apply({CombineSolids{ids[1], ids[3], BooleanKind::Intersect}});
                     }),
                 std::exception);
    EXPECT_EQ(firstDifference(cut, doc->snapshot()), "");
    auto copy = doc->apply({CopyEntity{ids[1], {0, 0, 25}}}).front();
    ASSERT_TRUE(solid(copy).extents);
    EXPECT_NEAR(solid(copy).extents->minimum.z, 28, 1e-6);
    doc->apply({RotateSolid{copy, {0, 2, 28}, {1, 2, 28}, 90}});
    const auto rotated = solid(copy);
    ASSERT_TRUE(rotated.extents);
    EXPECT_NEAR(rotated.extents->maximum.z, 58, 1e-6);
    EXPECT_NEAR(rotated.extents->minimum.y, -8, 1e-6);
    doc->saveCopy(file);
    auto reopened = Drawing::open(runtime, file);
    EXPECT_EQ(firstDifference(doc->snapshot(), reopened->snapshot()), "");
    // 切孔前后外包尺寸完全相同，部分建模器不提供体积。用两根探针检查孔内和板材实体内。
    const auto probes = reopened->apply({AddSolid{Cylinder{{10, 10, 2}, 2.9, 12}, L"0"}, AddSolid{Cylinder{{25, 10, 2}, 2.9, 12}, L"0"}});
    EXPECT_FALSE(reopened->interferes(ids[1], probes[0]));
    EXPECT_TRUE(reopened->interferes(ids[1], probes[1]));
    reopened->apply({SetLayerFlag{L"零件", LayerFlag::Locked, true}});
    EXPECT_TRUE(reopened->interferes(ids[1], probes[1]));
    EXPECT_THROW(reopened->apply({CombineSolids{ids[1], probes[1], BooleanKind::Subtract}}), std::invalid_argument);
}

TEST(OdaDrawing, UnionAndIntersectionRespectPreviousBatchEdits)
{
    Runtime runtime;
    auto doc = Drawing::create(runtime);
    const auto ids = doc->apply({AddSolid{Box{{0, 0, 0}, 10, 10, 10}, L"0"}, AddSolid{Box{{15, 2, 2}, 10, 5, 5}, L"0"}});
    ASSERT_FALSE(doc->interferes(ids[0], ids[1]));
    doc->apply({MoveEntity{ids[1], {-10, 0, 0}}, CombineSolids{ids[0], ids[1], BooleanKind::Intersect}});
    auto model = doc->snapshot();
    ASSERT_EQ(model.entities.size(), 1u);
    auto result = std::get<SolidInfo>(model.entities.at(ids[0]).geometry);
    ASSERT_TRUE(result.extents);
    EXPECT_NEAR(result.extents->minimum.x, 5, 1e-6);
    EXPECT_NEAR(result.extents->maximum.x, 10, 1e-6);
    if (result.volume)
        EXPECT_NEAR(*result.volume, 125, 1e-5);
    ASSERT_TRUE(doc->undo());
    doc->apply({MoveEntity{ids[1], {-10, 0, 0}}, CombineSolids{ids[0], ids[1], BooleanKind::Unite}});
    model = doc->snapshot();
    ASSERT_EQ(model.entities.size(), 1u);
    result = std::get<SolidInfo>(model.entities.at(ids[0]).geometry);
    ASSERT_TRUE(result.extents);
    EXPECT_NEAR(result.extents->maximum.x, 15, 1e-6);
    if (result.volume)
        EXPECT_NEAR(*result.volume, 1125, 1e-5);
}

TEST(OdaDrawing, ExtrusionPreservesProfileAndRespectsWorldHeight)
{
    Runtime runtime;
    auto doc = Drawing::create(runtime);
    auto ids = doc->apply({AddPolyline{rectangle({0, 20}, {40, 0}), L"0"}, AddCircle{{{10, 10}, 3}, L"0"}, AddLine{{{}, {1, 0}}, L"0"}});
    EXPECT_THROW(doc->apply({ExtrudeProfile{ids[2], 2, L"0"}}), std::invalid_argument);
    auto bodies = doc->apply({ExtrudeProfile{ids[0], 8, L"0"}, ExtrudeProfile{ids[1], -5, L"0"}});
    auto model = doc->snapshot();
    EXPECT_EQ(model.entities.size(), 5u);
    auto a = std::get<SolidInfo>(model.entities.at(bodies[0]).geometry);
    auto b = std::get<SolidInfo>(model.entities.at(bodies[1]).geometry);
    ASSERT_TRUE(a.extents && b.extents);
    EXPECT_NEAR(a.extents->maximum.z, 8, 1e-6);
    EXPECT_NEAR(b.extents->minimum.z, -5, 1e-6);
    EXPECT_THROW(doc->apply({MoveEntity{ids[0], {0, 0, 1}}}), std::invalid_argument);
    doc->apply({SetLayerFlag{L"0", LayerFlag::Locked, true}});
    EXPECT_THROW(doc->apply({EraseEntity{bodies[0]}}), std::invalid_argument);
}

TEST(OdaDrawing, FirstDimensionLeavesNoLayerOnRollbackOrUndo)
{
    Runtime runtime;
    auto d = Drawing::create(runtime);
    auto before = d->snapshot();
    auto place = [&] { d->apply({AddDimension{{DimensionKind::Aligned, {0, 0}, {40, 0}, {0, 5}}, L"0"}}); };
    EXPECT_THROW(d->atomic(
                     [&]
                     {
                         place();
                         throw std::logic_error("abort");
                     }),
                 std::logic_error);
    EXPECT_EQ(firstDifference(before, d->snapshot()), "");
    place();
    auto after = d->snapshot();
    ASSERT_TRUE(d->undo());
    EXPECT_EQ(firstDifference(before, d->snapshot()), "");
    ASSERT_TRUE(d->redo());
    EXPECT_EQ(firstDifference(after, d->snapshot()), "");
    d->undo();
    place();
    EXPECT_EQ(d->snapshot().entities.size(), 1u);
}

TEST(OdaDrawing, AnnotationsAndNamedBlocksSurviveDwgAndHistory)
{
    Runtime runtime;
    QTemporaryDir dir;
    const auto file = dir.filePath("尺寸块" CAD_FILE_EXT).toStdWString();
    auto d = Drawing::create(runtime);
    const auto ids = d->apply({AddLine{{{10, 20}, {40, 60}}, L"0"}, AddText{{{10, 25}, L"零件 A", 3, 0}, L"0"},
                               AddDimension{{DimensionKind::Aligned, {10, 20}, {40, 60}, {50, 60}}, L"0"},
                               AddDimension{{DimensionKind::Linear, {10, 20}, {40, 60}, {20, 5}}, L"0"},
                               AddDimension{{DimensionKind::Radius, {60, 30}, {65, 30}, {}, 0, 4}, L"0"},
                               AddDimension{{DimensionKind::Diameter, {70, 50}, {75, 50}, {}, 0, 5}, L"0"}});
    const auto initial = d->snapshot();
    EXPECT_EQ(initial.entities.size(), 6u);
    EXPECT_EQ(std::get<Dimension>(initial.entities.at(ids[2]).geometry).measurement(), 50);
    EXPECT_EQ(std::get<Dimension>(initial.entities.at(ids[3]).geometry).measurement(), 30);
    EXPECT_EQ(std::get<Dimension>(initial.entities.at(ids[5]).geometry).measurement(), 10);
    EXPECT_THROW(d->apply({OffsetEntity{ids[1], 2}}), std::invalid_argument);
    EXPECT_THROW(d->apply({AddDimension{{DimensionKind::Aligned, {}, {}, {}}, L"0"}}), std::invalid_argument);
    d->apply({SetText{ids[1], L"样件 B", 4, 0.2}});
    d->apply({DefineBlock{L"组件", {10, 20}, {ids[0], ids[1]}}});
    const auto ref = d->apply({InsertBlock{L"组件", {120, 20}, 2, pi / 2, L"0"}}).front();
    d->apply({RenameBlock{L"组件", L"组件A"}});
    auto model = d->snapshot();
    EXPECT_EQ(model.blocks.at(L"组件A").references, 1);
    const auto &b = std::get<BlockInstance>(model.entities.at(ref).geometry);
    EXPECT_EQ(b.name, L"组件A");
    EXPECT_EQ(b.scale.y, 2);
    EXPECT_EQ(std::get<TextLabel>(model.entities.at(ids[1]).geometry).content, L"样件 B");
    EXPECT_THROW(d->apply({DeleteBlock{L"组件A"}}), std::invalid_argument);
    ASSERT_TRUE(d->undo());
    EXPECT_EQ(d->snapshot().blocks.count(L"组件"), 1u);
    ASSERT_TRUE(d->redo());
    EXPECT_EQ(firstDifference(model, d->snapshot()), "");
    d->saveCopy(file);
    d.reset();
    d = Drawing::open(runtime, file);
    EXPECT_EQ(firstDifference(model, d->snapshot()), "");
    d->apply({EraseEntity{ref}});
    d->apply({DeleteBlock{L"组件A"}});
    EXPECT_TRUE(d->snapshot().blocks.empty());
}

TEST(OdaDrawing, WritesReadsEditsAndReopensWithoutChangingOriginal)
{
    Runtime runtime;
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const auto source = dir.filePath(QStringLiteral("原图 A" CAD_FILE_EXT));
    const auto target = dir.filePath(QStringLiteral("已改层" CAD_FILE_EXT));
    auto doc = Drawing::create(runtime);
    const auto handles = doc->apply(drawingBatch);
    ASSERT_EQ(handles.size(), 3u);
    const auto expected = doc->snapshot();
    EXPECT_EQ(expected.insertionUnits, 4);
    EXPECT_EQ(expected.layers.count(L"轮廓"), 1u);
    ASSERT_EQ(expected.entities.size(), 2u);
    const auto &line = std::get<Line>(expected.entities.at(handles[1]).geometry);
    const auto &circle = std::get<Circle>(expected.entities.at(handles[2]).geometry);
    EXPECT_DOUBLE_EQ(line.start.x, 0);
    EXPECT_DOUBLE_EQ(line.end.x, 120);
    EXPECT_DOUBLE_EQ(line.end.y, 0);
    EXPECT_DOUBLE_EQ(circle.center.x, 60);
    EXPECT_DOUBLE_EQ(circle.center.y, 30);
    EXPECT_DOUBLE_EQ(circle.radius, 12.5);
    EXPECT_DOUBLE_EQ(circle.normal.z, 1);
    doc->saveCopy(source.toStdWString());
    doc.reset();

    #ifdef AGENT_OCCT
    constexpr auto format = storage::FileFormat::Project;
    constexpr auto magic = storage::projectSignature;
#else
    constexpr auto format = storage::FileFormat::Dwg;
    constexpr auto magic = "AC1032";
#endif
    auto original = storage::DrawingSource::open(source, format);
    ASSERT_EQ(original.index(), 0u);
    auto fingerprint = std::get<0>(original)->fingerprint();
    EXPECT_EQ(fingerprint.signature, magic);
    std::get<0>(original).reset();
    doc = Drawing::open(runtime, source.toStdWString());
    EXPECT_EQ(firstDifference(expected, doc->snapshot()), "");
    QFile writer(source);
    EXPECT_FALSE(writer.open(QIODevice::ReadWrite));
    doc->apply({CreateLayer{L"改层"}, ChangeLayer{handles[1], L"改层"}});
    EXPECT_THROW(doc->saveCopy(source.toStdWString()), std::runtime_error);
    doc->saveCopy(target.toStdWString());
    doc.reset();
    auto modified = expected;
    modified.layers[L"改层"] = {};
    modified.entities.at(handles[1]).layer = L"改层";
    doc = Drawing::open(runtime, target.toStdWString());
    EXPECT_EQ(firstDifference(modified, doc->snapshot()), "");
    auto after = storage::DrawingSource::open(source, format);
    ASSERT_EQ(after.index(), 0u);
    EXPECT_EQ(fingerprint.sha256, std::get<0>(after)->fingerprint().sha256);
}

TEST(OdaDrawing, RollsBackPartialFailureAndGroupsUndoRedo)
{
    Runtime runtime;
    auto doc = Drawing::create(runtime);
    const auto before = doc->snapshot();
    EXPECT_THROW(doc->apply({CreateLayer{L"待回滚"}, AddCircle{{{0, 0}, -1}, L"待回滚"}}), std::invalid_argument);
    EXPECT_EQ(firstDifference(before, doc->snapshot()), "");
    EXPECT_FALSE(doc->undo());
    doc->apply(drawingBatch);
    auto committed = doc->snapshot();
    ASSERT_TRUE(doc->undo());
    EXPECT_EQ(firstDifference(before, doc->snapshot()), "");
    EXPECT_THROW(doc->apply({CreateLayer{L"坏批次"}, CreateLayer{L"坏批次"}}), std::invalid_argument);
    ASSERT_TRUE(doc->redo());
    EXPECT_EQ(firstDifference(committed, doc->snapshot()), "");
    EXPECT_THROW(doc->apply({CreateLayer{L"待回滚"}, CreateLayer{L"轮廓"}}), std::invalid_argument);
    EXPECT_EQ(firstDifference(committed, doc->snapshot()), "");
    ASSERT_TRUE(doc->undo());
    EXPECT_EQ(firstDifference(before, doc->snapshot()), "");
}

TEST(OdaDrawing, SdkFailureAfterFirstWriteDoesNotUndoPreviousCommand)
{
    Runtime runtime;
    auto doc = Drawing::create(runtime);
    const auto before = doc->snapshot();
    doc->apply(drawingBatch);
    const auto committed = doc->snapshot();
    // 让 SDK 在第二次实际写入时拒绝包含非法符号的层名，覆盖事务已开始之后的回滚路径。
#ifdef AGENT_OCCT
    EXPECT_THROW(doc->apply({CreateLayer{L"待撤回"}, CreateLayer{L"无效:层*"}}), std::invalid_argument);
#else
    EXPECT_THROW(doc->apply({CreateLayer{L"待撤回"}, CreateLayer{L"无效:层*"}}), std::runtime_error);
#endif
    EXPECT_EQ(firstDifference(committed, doc->snapshot()), "");
    ASSERT_TRUE(doc->undo());
    EXPECT_EQ(firstDifference(before, doc->snapshot()), "");
}

TEST(OdaDrawing, KeepsDocumentsIndependentAndRejectsWorkerAccess)
{
    auto runtime = std::make_unique<Runtime>();
    auto first = Drawing::create(*runtime);
    auto second = Drawing::create(*runtime);
    runtime.reset();
    first->apply(drawingBatch);
    EXPECT_TRUE(second->snapshot().entities.empty());
    auto job = std::async(std::launch::async, [&] { return first->snapshot(); });
    EXPECT_THROW((void)job.get(), std::logic_error);
    EXPECT_EQ(first->snapshot().entities.size(), 2u);
}
} // namespace
} // namespace pythonoda::oda
