#include "workspace.h"
#include <QAction>
#include <QApplication>
#include <QLineEdit>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTest>
#include <gtest/gtest.h>

namespace pythonoda
{
TEST(Workspace, ExercisesCommandInputSelectionCopyAndDocumentSwitch)
{
    oda::Runtime runtime;
    Workspace window(runtime);
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.addDrawing();
    window.show();
    QApplication::processEvents();
    auto *page = window.current();
    ASSERT_TRUE(page && page->ready());
#ifndef PYTHONODA_TEST_SCRIPTS
    EXPECT_FALSE(window.scripts.available());
    EXPECT_THROW(window.scripts.manage("load", "unused"), std::logic_error);
#endif
    auto *input = window.findChild<QLineEdit *>("command");
    ASSERT_NE(input, nullptr);
    auto enter = [&](QString text)
    {
        input->setText(text);
        QTest::keyClick(input, Qt::Key_Return);
        QApplication::processEvents();
    };
    enter("LAYER 轮廓");
    enter("LINE 0,0 120,0");
    enter("LINE 120,0 120,80");
    enter("LINE 120,80 0,80");
    enter("LINE 0,80 0,0");
    enter("LAYER 安装孔");
    for (auto center : {"15,15", "15,65", "105,15", "105,65"})
        enter(QString("CIRCLE %1 5").arg(center));
    enter("ZOOM_EXTENTS");
    ASSERT_EQ(page->session.model().entities.size(), 8u);
    const auto edge = page->view.project({20, 65}) / page->devicePixelRatioF();
    QTest::mouseClick(page, Qt::LeftButton, Qt::NoModifier, edge.toPoint());
    ASSERT_EQ(page->session.selection().size(), 1u);
    const auto &item = page->session.model().entities.at(*page->session.selection().begin());
    EXPECT_EQ(item.layer, L"安装孔");
    const auto capture = window.grab();
    ASSERT_TRUE(capture.save("workspace.png"));
    QTemporaryDir output(QDir::currentPath() + "/roundtrip-XXXXXX");
    ASSERT_TRUE(output.isValid());
    const auto file = output.filePath("四孔板.dwg");
    page->session.saveCopy(file.toStdWString());
    window.addDrawing(file);
    QApplication::processEvents();
    ASSERT_TRUE(window.current()->ready());
    EXPECT_EQ(firstDifference(page->session.model(), window.current()->session.model()), "");
    EXPECT_TRUE(window.current()->session.selection().empty());
    auto *tabs = window.findChild<QTabWidget *>();
    ASSERT_NE(tabs, nullptr);
    tabs->setCurrentIndex(0);
    EXPECT_EQ(window.current(), page);
    EXPECT_EQ(page->session.selection().size(), 1u);
    EXPECT_THROW(window.addDrawing(output.filePath("missing.dwg")), std::runtime_error);
    EXPECT_EQ(window.current(), page);
    output.setAutoRemove(false);
}

TEST(Workspace, SavesActiveWorkingFileAndRefreshesDirtyMark)
{
    QTemporaryDir dir;
    oda::Runtime runtime;
    Workspace window(runtime);
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.addDrawing();
    auto &page = *window.current();
    const auto file = dir.filePath("工作图.dwg");
    page.session.saveAs(file.toStdWString());
    page.execute("LINE 0,0 12,12");
    auto *tabs = window.findChild<QTabWidget *>();
    ASSERT_TRUE(tabs->tabText(0).endsWith('*'));
    for (auto *action : window.findChildren<QAction *>())
        if (action->shortcut() == QKeySequence(QKeySequence::Save))
            action->trigger();
    EXPECT_FALSE(page.session.modified());
    EXPECT_FALSE(tabs->tabText(0).endsWith('*'));
    EXPECT_EQ(tabs->tabToolTip(0), file);
    EXPECT_EQ(oda::Drawing::open(runtime, file.toStdWString())->snapshot().entities.size(), 1u);
    page.execute("UNDO");
    EXPECT_TRUE(page.session.modified());
    page.execute("REDO");
    EXPECT_FALSE(page.session.modified());
}
} // namespace pythonoda

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setStyle("Fusion");
    app.setFont(QFont("Microsoft YaHei UI", 10));
    testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
