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
    const auto file = dir.filePath("尺寸块.dwg").toStdWString();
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
    const auto source = dir.filePath(QStringLiteral("原图 A.dwg"));
    const auto target = dir.filePath(QStringLiteral("已改层.dwg"));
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

    auto original = storage::DrawingSource::open(source);
    ASSERT_EQ(original.index(), 0u);
    auto fingerprint = std::get<0>(original)->fingerprint();
    EXPECT_EQ(fingerprint.signature, "AC1032");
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
    auto after = storage::DrawingSource::open(source);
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
    EXPECT_THROW(doc->apply({CreateLayer{L"待撤回"}, CreateLayer{L"无效:层*"}}), std::runtime_error);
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
