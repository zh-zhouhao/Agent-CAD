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
