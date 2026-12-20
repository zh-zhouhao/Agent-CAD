#include <QTemporaryDir>
#include <gtest/gtest.h>
#include <pythonoda/commands/session.h>

namespace pythonoda
{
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
    a.saveCopy(dir.filePath("copy.dwg").toStdWString());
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
    const auto path = dir.filePath("零件.dwg").toStdWString();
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
        reader.saveAs(dir.filePath("用户工作图.dwg").toStdWString());
        EXPECT_FALSE(reader.modified());
    }
    EXPECT_FALSE(s.save().empty());
    EXPECT_FALSE(s.modified());
    EXPECT_EQ(firstDifference(s.model(), oda::Drawing::open(runtime, path)->snapshot()), "");
    EXPECT_THROW(s.runCommand([&] { s.saveAs(dir.filePath("半成品.dwg").toStdWString()); }), std::logic_error);
    EXPECT_FALSE(QFile::exists(dir.filePath("半成品.dwg")));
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
    const auto file = dir.filePath("图层.dwg").toStdWString();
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
    const auto file = dir.filePath("圆弧和折线.dwg").toStdWString();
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
} // namespace pythonoda
