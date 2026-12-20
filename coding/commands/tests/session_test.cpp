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
} // namespace pythonoda
