#include <QTemporaryDir>
#include <gtest/gtest.h>
#include <pythonoda/commands/session.h>

namespace pythonoda
{
TEST(CommandSession, MirrorsArcsAndArraysWithOneUndo)
{
    oda::Runtime runtime;
    Session s(oda::Drawing::create(runtime));
    s.execute("ARC 1,0 2,1 3,0");
    auto id = s.model().entities.begin()->first;
    s.select({id}, false, false);
    s.execute("MIRROR 0,0 0,1");
    auto arc = std::get<Arc>(s.model().entities.rbegin()->second.geometry);
    EXPECT_NEAR(arc.center.x, -2, 1e-8);
    EXPECT_NEAR(arcPoint(arc, .5).y, 1, 1e-8);
    s.execute("UNDO");
    EXPECT_THROW(s.execute("ARRAY 9999999 9999999 3 4"), std::invalid_argument);
    EXPECT_TRUE(s.canRedo());
    s.execute("ARRAY 2 3 -4 5");
    EXPECT_EQ(s.model().entities.size(), 6u);
    s.execute("UNDO");
    s.execute("ARRAYPOLAR 0,0 4");
    EXPECT_EQ(s.model().entities.size(), 4u);
    EXPECT_NEAR(std::get<Arc>(s.model().entities.rbegin()->second.geometry).center.y, -2, 1e-9);
    s.execute("UNDO");
    EXPECT_EQ(s.model().entities.size(), 1u);
    s.execute("TEXT 3,4 2 0 板  A");
    EXPECT_EQ(std::get<TextLabel>(s.model().entities.rbegin()->second.geometry).content, L"板  A");
    s.execute("DIMVERTICAL 0,0 12,6 14,2");
    EXPECT_NEAR(std::get<Dimension>(s.model().entities.rbegin()->second.geometry).measurement(), 6, 1e-9);
}

TEST(CommandSession, MirrorMixedGeometryAndRejectLockedBatch)
{
    oda::Runtime runtime;
    Session s(oda::Drawing::create(runtime));
    s.execute("RECT 1,1 4,4");
    auto id = s.model().entities.begin()->first;
    s.select({id}, false, false);
    s.execute("BLOCK 样件 1,1");
    s.execute("INSERT 样件 5,5 2 30");
    auto ref = s.model().entities.rbegin()->first;
    s.select({id, ref}, false, false);
    s.execute("MIRROR 0,0 1,0");
    const auto &copy = std::get<BlockInstance>(s.model().entities.rbegin()->second.geometry);
    EXPECT_NEAR(copy.position.y, -5, 1e-9);
    EXPECT_LT(copy.scale.x * copy.scale.y, 0);
    const auto &path = std::get<Polyline>(std::next(s.model().entities.rbegin())->second.geometry);
    EXPECT_TRUE(path.closed);
    EXPECT_NEAR(path.points.at(2).y, -4, 1e-9);
    QTemporaryDir dir;
    s.saveCopy(dir.filePath("镜像" CAD_FILE_EXT).toStdWString());
    s.execute("LAYER 锁定");
    s.execute("CIRCLE 3,4 1");
    auto locked = s.model().entities.rbegin()->first;
    s.execute("LAYLOCK 锁定");
    s.select({id, locked}, false, false);
    const auto before = s.model();
    EXPECT_THROW(s.execute("ARRAY 1 5 10 0"), std::invalid_argument);
    EXPECT_THROW(s.execute("MIRROR 1,1 2,2"), std::invalid_argument);
    EXPECT_EQ(firstDifference(before, s.model()), "");
}

TEST(CommandSession, ExtendAndFilletRespectPickedEndsUndoAndDwg)
{
    oda::Runtime runtime;
    Session s(oda::Drawing::create(runtime));
    const auto ids = s.apply({oda::AddLine{{{0, 0}, {6, 0}}, L"0"}, oda::AddLine{{{10, 1}, {10, 10}}, L"0"}, oda::AddCircle{{{14, 0}, 2}, L"0"},
                              oda::AddPolyline{rectangle({15, -1}, {16, 1}), L"0"}});
    auto h = [](Handle id) { return QString::fromStdString(formatHandle(id)); };
    s.select({ids[1], ids[2], ids[3]}, false, false);
    EXPECT_THROW(s.execute("EXTEND " + h(ids[0]) + " 1,0"), std::invalid_argument);
    s.execute("EXTEND " + h(ids[0]) + " 5,0");
    EXPECT_EQ(std::get<Line>(s.model().entities.at(ids[0]).geometry).end.x, 12);
    auto before = s.model();
    auto fillet = [&](QString r) { s.execute("FILLET " + r + " " + h(ids[0]) + " 2,0 " + h(ids[1]) + " 10,5"); };
    EXPECT_THROW(fillet("11"), std::invalid_argument);
    fillet("2");
    EXPECT_NEAR(std::get<Line>(s.model().entities.at(ids[0]).geometry).end.x, 8, 1e-9);
    auto arc = std::get<Arc>(s.model().entities.rbegin()->second.geometry);
    EXPECT_NEAR(arc.center.x, 8, 1e-9);
    EXPECT_NEAR(arc.center.y, 2, 1e-9);
    EXPECT_NEAR(arc.sweep, pi / 2, 1e-9);
    QTemporaryDir dir;
    s.saveCopy(dir.filePath("fillet" CAD_FILE_EXT).toStdWString());
    s.execute("UNDO");
    EXPECT_EQ(firstDifference(before, s.model()), "");
    fillet("0");
    EXPECT_NEAR(std::get<Line>(s.model().entities.at(ids[1]).geometry).start.y, 0, 1e-9);
    EXPECT_EQ(s.model().entities.size(), 4u);
}

TEST(CommandSession, RecordsCommittedEditsAcrossUndoRedoAndBranches)
{
    oda::Runtime runtime;
    Session s(oda::Drawing::create(runtime));
    s.execute("LINE 0,0 1,0");
    s.startRecording();
    EXPECT_THROW(s.startRecording(), std::logic_error);
    s.execute("UNDO");
    s.execute("REDO");
    EXPECT_EQ(s.recordedCount(), 0u);
    EXPECT_THROW(s.runCommand(
                     [&]
                     {
                         s.execute("LAYER Aborted");
                         s.execute("CIRCLE 1,1 -5");
                     }),
                 std::exception);
    EXPECT_EQ(s.recordedCount(), 0u);
    s.runCommand(
        [&]
        {
            s.execute("LAYER Parts");
            s.execute("CIRCLE 4,5 2");
        });
    EXPECT_EQ(s.recordedCount(), 1u);
    s.execute("UNDO");
    EXPECT_EQ(s.recordedCount(), 0u);
    s.execute("REDO");
    EXPECT_EQ(s.recordedCount(), 1u);
    const auto id = s.model().entities.rbegin()->first;
    s.select({id}, false, false);
    s.execute("MOVE 2,1");
    s.execute("UNDO");
    s.execute("RADIUS 3");
    const auto recording = s.stopRecording();
    EXPECT_FALSE(s.recording());
    ASSERT_EQ(recording.size(), 2u);
    ASSERT_EQ(recording[0].edits.size(), 2u);
    EXPECT_EQ(recording[0].edits.back().result, id);
    ASSERT_EQ(recording[1].edits.size(), 1u);
    EXPECT_EQ(recording[1].edits.front().sourceType, L"CIRCLE");
    EXPECT_EQ(recording[1].edits.front().field, oda::GeometryField::Radius);
    EXPECT_FALSE(s.canRedo());
    EXPECT_THROW(s.stopRecording(), std::logic_error);
}

TEST(CommandSession, DocumentsKeepSeparateLayersSelectionsAndHistory)
{
    oda::Runtime runtime;
    Session a(oda::Drawing::create(runtime));
    Session b(oda::Drawing::create(runtime));
    a.execute("LAYER Outline 1");
    a.execute("line 1,2 10,20");
    a.execute("CIRCLE 4,3 1.5");
    a.select({a.model().entities.begin()->first}, false, false);
    a.select({a.model().entities.rbegin()->first}, true, false);
    EXPECT_TRUE(b.selection().empty());
    EXPECT_FALSE(b.modified());
    EXPECT_EQ(b.layer(), L"0");
    EXPECT_EQ(a.selection().size(), 2u);
    const auto original = a.model();
    a.execute("CHPROP 0");
    for (auto id : a.selection())
        EXPECT_EQ(a.model().entities.at(id).layer, L"0");
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    a.saveCopy(dir.filePath("copy" CAD_FILE_EXT).toStdWString());
    EXPECT_TRUE(a.modified());
    a.execute("UNDO");
    EXPECT_EQ(firstDifference(original, a.model()), "");
    EXPECT_THROW(a.execute("LINE 1,2 10,20,5"), std::invalid_argument);
    a.execute("REDO");
    for (auto id : a.selection())
        EXPECT_EQ(a.model().entities.at(id).layer, L"0");
    for (int i = 0; i < 4; ++i)
        a.execute("UNDO");
    EXPECT_FALSE(a.modified());
    EXPECT_TRUE(a.selection().empty());
    EXPECT_EQ(a.layer(), L"0");
}

TEST(CommandSession, MovesAndErasesSelectionInSingleUndoSteps)
{
    oda::Runtime runtime;
    Session s(oda::Drawing::create(runtime));
    s.execute("LINE 10,20 50,70");
    s.execute("CIRCLE 12,30 2");
    const auto before = s.model();
    s.select({before.entities.begin()->first, before.entities.rbegin()->first}, false, false);
    s.execute("MOVE 5,-3");
    auto moved = s.model();
    const auto &line = std::get<Line>(moved.entities.begin()->second.geometry);
    EXPECT_DOUBLE_EQ(line.start.x, 15);
    EXPECT_DOUBLE_EQ(line.end.y, 67);
    EXPECT_DOUBLE_EQ(std::get<Circle>(moved.entities.rbegin()->second.geometry).center.y, 27);
    s.execute("ERASE");
    EXPECT_TRUE(s.selection().empty());
    EXPECT_TRUE(s.model().entities.empty());
    s.execute("UNDO");
    EXPECT_EQ(firstDifference(moved, s.model()), "");
    s.execute("UNDO");
    EXPECT_EQ(firstDifference(before, s.model()), "");
    s.execute("LINE 0,0 2,2");
    EXPECT_THROW(s.execute("REDO"), std::logic_error);
}

TEST(CommandSession, NestedWritesAreVisibleAndARejectedCommandCannotCommit)
{
    oda::Runtime runtime;
    Session s(oda::Drawing::create(runtime));
    const auto before = s.model();
    auto first = [&]
    {
        s.execute("LAYER Layout");
        s.execute("LINE 0,0 2,0");
        EXPECT_EQ(s.model().entities.size(), 1u);
    };
    EXPECT_THROW(s.runCommand(
                     [&]
                     {
                         first();
                         throw std::runtime_error("after write");
                     }),
                 std::runtime_error);
    EXPECT_EQ(firstDifference(before, s.model()), "");
    EXPECT_FALSE(s.modified());
    EXPECT_THROW(s.runCommand(
                     [&]
                     {
                         first();
                         try
                         {
                             s.execute("CIRCLE 0,0 -1");
                         }
                         catch (const std::invalid_argument &)
                         {
                         }
                     }),
                 std::runtime_error);
    EXPECT_EQ(firstDifference(before, s.model()), "");
    s.runCommand(
        [&]
        {
            first();
            s.execute("CIRCLE 2,2 1");
        });
    EXPECT_EQ(s.model().entities.size(), 2u);
    s.execute("UNDO");
    EXPECT_EQ(firstDifference(before, s.model()), "");
    EXPECT_FALSE(s.modified());
}

TEST(CommandSession, SavePointTracksBranchesAndBackupsAcrossRealDwgWrites)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    oda::Runtime runtime;
    Session s(oda::Drawing::create(runtime));
    const auto path = dir.filePath("零件" CAD_FILE_EXT).toStdWString();
    s.execute("LINE 0,0 5,5");
    const auto first = s.model();
    s.saveAs(path);
    EXPECT_FALSE(s.modified());
    EXPECT_EQ(s.drawing().path(), std::filesystem::path(path));
    s.execute("CIRCLE 2,2 2");
    const auto second = s.model();
    auto backup = s.save();
    EXPECT_FALSE(s.modified());
    EXPECT_TRUE(s.save().empty());
    EXPECT_EQ(firstDifference(first, oda::Drawing::open(runtime, backup)->snapshot()), "");
    EXPECT_EQ(firstDifference(second, oda::Drawing::open(runtime, path)->snapshot()), "");
    s.execute("UNDO");
    EXPECT_TRUE(s.modified());
    EXPECT_EQ(firstDifference(first, s.model()), "");
    s.execute("REDO");
    EXPECT_FALSE(s.modified());
    s.execute("UNDO");
    s.execute("CIRCLE 1,1 3");
    EXPECT_TRUE(s.modified());
    EXPECT_THROW(s.execute("REDO"), std::logic_error);
    EXPECT_THROW(s.saveAs(path), std::runtime_error);
    EXPECT_TRUE(s.modified());
    {
        Session reader(oda::Drawing::open(runtime, path));
        EXPECT_FALSE(reader.drawing().hasWorkingFile());
        reader.execute("CIRCLE 0,0 3");
        EXPECT_THROW(reader.save(), std::logic_error);
        EXPECT_THROW(s.save(), std::runtime_error);
        EXPECT_TRUE(s.modified());
        EXPECT_EQ(firstDifference(second, oda::Drawing::open(runtime, path)->snapshot()), "");
        reader.saveAs(dir.filePath("用户工作图" CAD_FILE_EXT).toStdWString());
        EXPECT_FALSE(reader.modified());
    }
    EXPECT_FALSE(s.save().empty());
    EXPECT_FALSE(s.modified());
    EXPECT_EQ(firstDifference(s.model(), oda::Drawing::open(runtime, path)->snapshot()), "");
    EXPECT_THROW(s.runCommand([&] { s.saveAs(dir.filePath("半成品" CAD_FILE_EXT).toStdWString()); }), std::logic_error);
    EXPECT_FALSE(QFile::exists(dir.filePath("半成品" CAD_FILE_EXT)));
}

TEST(CommandSession, HiddenAndLockedLayersRespectPickingEditingAndHistory)
{
    QTemporaryDir dir;
    oda::Runtime runtime;
    Session s(oda::Drawing::create(runtime));
    s.execute("LAYER Cut 1");
    s.execute("CIRCLE 1,1 2");
    const auto id = s.model().entities.begin()->first;
    s.select({id}, false, false);
    s.execute("LAYLOCK cut 1");
    auto locked = s.revision();
    s.execute("LAYLOCK Cut 1");
    EXPECT_EQ(s.revision(), locked);
    EXPECT_EQ(s.selection().size(), 1u);
    EXPECT_THROW(s.execute("MOVE 2,0"), std::invalid_argument);
    EXPECT_THROW(s.execute("LINE 0,0 10,0"), std::invalid_argument);
    s.execute("LAYOFF Cut 1");
    EXPECT_TRUE(s.selection().empty());
    s.select({id}, false, false);
    EXPECT_TRUE(s.selection().empty());
    const auto file = dir.filePath("图层" CAD_FILE_EXT).toStdWString();
    s.saveCopy(file);
    EXPECT_EQ(firstDifference(s.model(), oda::Drawing::open(runtime, file)->snapshot()), "");
    s.execute("UNDO");
    EXPECT_TRUE(s.model().visible(id));
    s.execute("REDO");
    s.execute("LAYUNLOCK Cut 1");
    EXPECT_THROW(s.execute("LINE 0,0 10,0"), std::invalid_argument);
    s.execute("LAYON Cut 1");
    s.execute("LINE 0,0 10,0");
    EXPECT_EQ(s.model().entities.size(), 2u);
}

TEST(CommandSession, EditsPropertiesInPlaceWithAtomicRadiusUpdates)
{
    oda::Runtime runtime;
    Session s(oda::Drawing::create(runtime));
    s.execute("LINE 0,0 10,0");
    const auto line = s.model().entities.begin()->first;
    s.select({line}, false, false);
    s.execute("STARTPOINT 2,3");
    s.execute("ENDPOINT 16,0");
    EXPECT_DOUBLE_EQ(std::get<Line>(s.model().entities.at(line).geometry).start.y, 3);
    EXPECT_THROW(s.execute("STARTPOINT 16,0"), std::invalid_argument);
    s.execute("CIRCLE 1,1 5");
    const auto a = s.model().entities.rbegin()->first;
    s.select({a}, false, false);
    s.execute("CENTER 10,12");
    s.execute("LAYER Locked");
    s.execute("CIRCLE 0,0 8");
    const auto b = s.model().entities.rbegin()->first;
    s.execute("LAYLOCK Locked");
    s.select({a, b}, false, false);
    const auto before = s.model();
    EXPECT_THROW(s.execute("RADIUS 9"), std::invalid_argument);
    EXPECT_EQ(firstDifference(before, s.model()), "");
    s.execute("LAYUNLOCK Locked");
    s.execute("RADIUS 9");
    s.execute("RADIUS 9");
    EXPECT_DOUBLE_EQ(std::get<Circle>(s.model().entities.at(a).geometry).center.y, 12);
    EXPECT_DOUBLE_EQ(std::get<Circle>(s.model().entities.at(b).geometry).radius, 9);
    s.execute("UNDO");
    EXPECT_DOUBLE_EQ(std::get<Circle>(s.model().entities.at(a).geometry).radius, 5);
    EXPECT_DOUBLE_EQ(std::get<Circle>(s.model().entities.at(b).geometry).radius, 8);
    EXPECT_THROW(s.execute("RADIUS -2"), std::invalid_argument);
    s.execute("REDO");
    EXPECT_DOUBLE_EQ(std::get<Circle>(s.model().entities.at(a).geometry).radius, 9);
}

TEST(CommandSession, RoundTripsArcAndLightweightPolylines)
{
    QTemporaryDir dir;
    oda::Runtime runtime;
    Session s(oda::Drawing::create(runtime));
    s.execute("PLINE 0,0 20,10 30,0");
    s.execute("RECTANG 40,10 5,25");
    s.execute("ARC 0,0 5,5 10,0");
    const auto original = s.model();
    ASSERT_EQ(original.entities.size(), 3u);
    auto it = original.entities.begin();
    EXPECT_FALSE(std::get<Polyline>(it++->second.geometry).closed);
    const auto &rect = std::get<Polyline>(it++->second.geometry);
    EXPECT_TRUE(rect.closed);
    EXPECT_EQ(rect.points.size(), 4u);
    const auto &arc = std::get<Arc>(it->second.geometry);
    EXPECT_NEAR(arcPoint(arc, 0.5).y, 5, 1e-8);
    EXPECT_NEAR(arc.sweep, pi, 1e-8);
    s.select({it->first, original.entities.begin()->first}, false, false);
    s.execute("MOVE 3,4");
    s.execute("UNDO");
    EXPECT_EQ(firstDifference(original, s.model()), "");
    EXPECT_THROW(s.execute("ARC 0,0 1,1 2,2"), std::invalid_argument);
    EXPECT_THROW(s.execute("PLINE 0,0 0,0"), std::invalid_argument);
    EXPECT_THROW(s.execute("RECTANG 0,0 0,6"), std::invalid_argument);
    s.execute("ARC 0,-5 5,0 0,5");
    s.execute("PLINE 0,0 10,0 10,10 C");
    const auto file = dir.filePath("圆弧和折线" CAD_FILE_EXT).toStdWString();
    s.saveCopy(file);
    EXPECT_EQ(firstDifference(s.model(), oda::Drawing::open(runtime, file)->snapshot()), "");
}

TEST(CommandSession, CopiesAndRotatesMixedSelectionsAtomically)
{
    oda::Runtime runtime;
    Session s(oda::Drawing::create(runtime));
    s.execute("LINE 1,0 10,0");
    s.execute("ARC 10,0 0,10 -10,0");
    s.execute("CIRCLE 10,0 4");
    s.execute("LAYER Outline");
    s.execute("RECT 0,0 5,8");
    const auto before = s.model();
    for (const auto &[id, entity] : before.entities)
        s.select({id}, true, false);
    s.execute("COPY 100,0");
    EXPECT_EQ(s.model().entities.size(), 8u);
    EXPECT_EQ(std::get<Polyline>(s.model().entities.rbegin()->second.geometry).points[0].x, 100);
    s.execute("ROTATE 0,0 90");
    const auto &line = std::get<Line>(s.model().entities.begin()->second.geometry);
    EXPECT_NEAR(line.end.y, 10, 1e-8);
    EXPECT_NEAR(line.end.x, 0, 1e-8);
    s.execute("UNDO");
    s.execute("UNDO");
    EXPECT_EQ(firstDifference(s.model(), before), "");
    s.execute("LAYLOCK Outline");
    const auto locked = s.model();
    EXPECT_THROW(s.execute("COPY 5,5"), std::invalid_argument);
    EXPECT_THROW(s.execute("ROTATE 0,0 90"), std::invalid_argument);
    EXPECT_EQ(firstDifference(s.model(), locked), "");
}

TEST(CommandSession, OffsetRespectsSideAndKeepsSource)
{
    oda::Runtime runtime;
    Session s(oda::Drawing::create(runtime));
    auto selectLast = [&] { s.select({s.model().entities.rbegin()->first}, false, false); };
    s.execute("LINE 0,0 10,0");
    selectLast();
    ASSERT_NO_THROW(s.execute("OFFSET 2 5,6"));
    EXPECT_NEAR(std::get<Line>(s.model().entities.rbegin()->second.geometry).start.y, 2, 1e-8);
    s.execute("CIRCLE 30,0 5");
    selectLast();
    ASSERT_NO_THROW(s.execute("OFFSET 2 30,1"));
    EXPECT_NEAR(std::get<Circle>(s.model().entities.rbegin()->second.geometry).radius, 3, 1e-8);
    s.execute("UNDO");
    const auto preview = s.drawing().previewCurve(oda::OffsetEntity{*s.selection().begin(), 2, Point3d{30, 1}});
    ASSERT_EQ(preview.size(), 1u);
    EXPECT_NEAR(std::get<Circle>(preview[0].geometry).radius, 3, 1e-8);
    EXPECT_TRUE(s.canRedo());
    EXPECT_THROW(s.execute("OFFSET -6"), std::invalid_argument);
    s.execute("REDO");
    s.execute("RECT 0,0 10,10");
    selectLast();
    ASSERT_NO_THROW(s.execute("OFFSET 2 5,-3"));
    const auto &path = std::get<Polyline>(s.model().entities.rbegin()->second.geometry);
    EXPECT_TRUE(path.closed);
    for (auto p : path.points)
        EXPECT_NEAR(std::abs(p.y - 5), 7, 1e-8);
    s.execute("ARC 5,0 0,5 -5,0");
    selectLast();
    ASSERT_NO_THROW(s.execute("OFFSET 2"));
    EXPECT_NEAR(std::get<Arc>(s.model().entities.rbegin()->second.geometry).radius, 7, 1e-8);
    EXPECT_EQ(s.model().entities.size(), 8u);
}

TEST(CommandSession, OffsetsBothDirectionsForOpenAndReversedPaths)
{
    oda::Runtime runtime;
    Session s(oda::Drawing::create(runtime));
    for (const auto *cmd : {"PLINE 0,0 10,0 10,10", "PLINE 0,0 0,10 10,10 10,0 C", "RECT 0,0 10,10"})
    {
        s.execute(cmd);
        auto id = s.model().entities.rbegin()->first;
        for (auto y : {-2, 2})
        {
            SCOPED_TRACE(cmd);
            s.select({id}, false, false);
            ASSERT_NO_THROW(s.execute(QString("OFFSET 2 5,%1").arg(y)));
            const auto &path = std::get<Polyline>(s.model().entities.rbegin()->second.geometry);
            double low = 100, right = -100;
            for (auto p : path.points)
            {
                low = std::min(low, p.y);
                right = std::max(right, p.x);
            }
            EXPECT_NEAR(low, y, 1e-8);
            EXPECT_NEAR(right, 10 - y, 1e-8);
        }
    }
}

TEST(CommandSession, TrimsBetweenFiniteCuttersWithUndoAndRedo)
{
    QTemporaryDir dir;
    oda::Runtime runtime;
    Session s(oda::Drawing::create(runtime));
    s.execute("LINE 0,0 100,0");
    auto target = s.model().entities.begin()->first;
    for (auto x : {30, 70})
    {
        s.execute(QString("LINE %1,-10 %1,10").arg(x));
        s.select({s.model().entities.rbegin()->first}, true, false);
    }
    const auto before = s.model();
    const auto command = QString("TRIM %1 ").arg(target, 0, 16);
    EXPECT_THROW(s.execute(command + "30,0"), std::invalid_argument);
    const auto &cutters = s.selection();
    const auto resultPreview = s.drawing().previewCurve(oda::TrimEntity{target, {cutters.begin(), cutters.end()}, {50, 0}});
    ASSERT_EQ(resultPreview.size(), 2u);
    EXPECT_NEAR(std::get<Line>(resultPreview[0].geometry).end.x, 30, 1e-8);
    EXPECT_EQ(firstDifference(s.model(), before), "");
    s.execute(command + "50,0");
    ASSERT_EQ(s.model().entities.size(), 4u);
    auto result = s.model();
    EXPECT_NEAR(std::get<Line>(result.entities.at(target).geometry).end.x, 30, 1e-8);
    EXPECT_NEAR(std::get<Line>(result.entities.rbegin()->second.geometry).start.x, 70, 1e-8);
    s.execute("UNDO");
    EXPECT_EQ(firstDifference(s.model(), before), "");
    s.execute("REDO");
    EXPECT_EQ(firstDifference(s.model(), result), "");
    auto path = dir.filePath("trim" CAD_FILE_EXT).toStdWString();
    s.saveCopy(path);
    EXPECT_EQ(firstDifference(result, oda::Drawing::open(runtime, path)->snapshot()), "");
}

TEST(CommandSession, InvalidCutsAndLockedSourceLeaveDatabaseIntact)
{
    oda::Runtime runtime;
    Session s(oda::Drawing::create(runtime));
    s.execute("CIRCLE 0,0 10");
    auto id = s.model().entities.begin()->first;
    s.execute("LAYER Limits");
    for (int y : {10, 20})
    {
        s.execute(QString("LINE -20,%1 20,%1").arg(y));
        const auto before = s.model();
        auto cutter = before.entities.rbegin()->first;
        EXPECT_THROW(s.apply({oda::TrimEntity{id, {cutter}, {0, -10}}}), std::invalid_argument);
        EXPECT_EQ(firstDifference(s.model(), before), "");
    }
    s.execute("LINE -20,0 20,0");
    auto edge = s.model().entities.rbegin()->first;
    s.execute("LAYLOCK Limits");
    auto before = s.model();
    EXPECT_THROW(s.apply({oda::OffsetEntity{edge, 1, {}}}), std::invalid_argument);
    EXPECT_THROW(s.apply({oda::TrimEntity{edge, {id}, {0, 0}}}), std::invalid_argument);
    EXPECT_EQ(firstDifference(s.model(), before), "");
    ASSERT_NO_THROW(s.apply({oda::TrimEntity{id, {edge}, {0, -10}}}));
    s.execute("UNDO");
    EXPECT_EQ(firstDifference(s.model(), before), "");
}

TEST(CommandSession, TrimsCircleIntoArcAndKeepsHandle)
{
    oda::Runtime runtime;
    Session s(oda::Drawing::create(runtime));
    s.execute("CIRCLE 0,0 10");
    const auto target = s.model().entities.begin()->first;
    s.execute("LINE 0,-20 0,20");
    const auto before = s.model();
    s.apply({oda::TrimEntity{target, {before.entities.rbegin()->first}, {10, 0}}});
    const auto &arc = std::get<Arc>(s.model().entities.at(target).geometry);
    EXPECT_NEAR(arcPoint(arc, 0.5).x, -10, 1e-8);
    s.execute("UNDO");
    EXPECT_EQ(firstDifference(s.model(), before), "");
}

TEST(CommandSession, TrimsArcAndOpenPolylineAtRealCrossings)
{
    oda::Runtime runtime;
    Session s(oda::Drawing::create(runtime));
    s.execute("LINE 0,-5 0,20");
    const auto edge = s.model().entities.begin()->first;
    for (const auto *text : {"ARC 10,0 0,10 -10,0", "PLINE -10,4 5,4 10,9", "RECT -10,0 10,10"})
    {
        s.execute(text);
        const auto before = s.model();
        const auto target = before.entities.rbegin()->first;
        ASSERT_NO_THROW(s.apply({oda::TrimEntity{target, {edge}, {8, 6}}})) << text;
        EXPECT_TRUE(s.model().entities.count(target));
        s.execute("UNDO");
        EXPECT_EQ(firstDifference(s.model(), before), "");
    }
}
} // namespace pythonoda
