#include "workspace.h"
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QLineEdit>
#include <QTemporaryDir>
#include <QTest>
#include <gtest/gtest.h>

namespace pythonoda
{
TEST(PythonHost, RunsScriptsAndPluginsOnTheLiveDocument)
{
    oda::Runtime runtime;
    Workspace window(runtime);
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.addDrawing();
    window.show();
    QApplication::processEvents();
    auto &scripts = window.scripts;
    ASSERT_TRUE(scripts.available());
    auto *page = window.current();
    auto &session = page->session;
    const auto original = session.model();
    const auto root = QString::fromWCharArray(PYTHONODA_TEST_SCRIPTS);
    const auto plate = root + "/plugins/plate/plugin.json";
    const auto holes = root + "/plugins/holes/plugin.json";
    QTemporaryDir temp;
    ASSERT_TRUE(temp.isValid());
    auto write = [&](QString name, QByteArray data)
    {
        QFile file(temp.filePath(name));
        if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size())
            throw std::runtime_error("Cannot write test script");
        return file.fileName();
    };
    auto run = [&](QByteArray code) { return scripts.execute(*page, {}, "script", write("验证脚本.py", code)); };
    scripts.manage("load", plate);
    ASSERT_TRUE(scripts.registered("plate"));
    scripts.manage("load", holes);
    EXPECT_THROW(scripts.manage("load", plate), std::runtime_error);
    auto *input = window.findChild<QLineEdit *>("command");
    ASSERT_NE(input, nullptr);
    auto enter = [&](const QString &line)
    {
        input->setText(line);
        QTest::keyClick(input, Qt::Key_Return);
        QApplication::processEvents();
    };
    enter("PLATE");
    ASSERT_EQ(session.model().entities.size(), 16u);
    int lines = 0, circles = 0;
    for (const auto &[id, item] : session.model().entities)
    {
        if (std::holds_alternative<Line>(item.geometry))
            ++lines;
        if (std::holds_alternative<Circle>(item.geometry))
        {
            ++circles;
            EXPECT_EQ(item.layer, L"HOLES");
        }
    }
    EXPECT_EQ(lines, 12);
    EXPECT_EQ(circles, 4);
    // 选择与十字中心线错开的 3-4-5 圆周点，避免同时拾取两种图元。
    const auto edge = page->view.project({18, 79}) / page->devicePixelRatioF();
    QTest::mouseClick(page, Qt::LeftButton, Qt::NoModifier, edge.toPoint());
    ASSERT_EQ(session.selection().size(), 1u);
    ASSERT_TRUE(window.grab().save("python-workspace.png"));
    QTemporaryDir output(QDir::currentPath() + "/python-plate-XXXXXX");
    ASSERT_TRUE(output.isValid());
    auto drawing = output.filePath("Python四孔板.dwg");
    session.saveCopy(drawing.toStdWString());
    auto reopened = oda::Drawing::open(runtime, drawing.toStdWString());
    EXPECT_EQ(firstDifference(session.model(), reopened->snapshot()), "");
    reopened.reset();
    output.setAutoRemove(false);
    enter("UNDO");
    EXPECT_EQ(firstDifference(original, session.model()), "");
    EXPECT_FALSE(session.modified());

    scripts.manage("disable", "pythonoda.plate");
    EXPECT_FALSE(scripts.registered("PLATE"));
    EXPECT_TRUE(scripts.registered("MOVE_HOLES"));
    scripts.manage("load", plate);
    EXPECT_TRUE(scripts.registered("PLATE"));
    auto broken = write("plugin.json", R"({"id":"broken","version":"1","name":"故障插件","entry":"broken.py","api_version":1})");
    write("broken.py", "import cad\n@cad.command('PARTIAL')\ndef partial(): pass\nraise RuntimeError('broken')\n");
    EXPECT_THROW(scripts.manage("load", broken), std::runtime_error);
    EXPECT_FALSE(scripts.registered("PARTIAL"));
    EXPECT_TRUE(scripts.registered("PLATE"));
    EXPECT_EQ(scripts.plugins().size(), 2u);
    write("broken.py", "import cad\n@cad.command('LINE')\ndef override(): pass\n");
    EXPECT_THROW(scripts.manage("load", broken), std::runtime_error);
    EXPECT_FALSE(scripts.registered("LINE"));
    ASSERT_TRUE(QDir(temp.path()).mkdir("sub"));
    auto outside = write("sub/plugin.json", R"({"id":"escape","version":"1","name":"越界","entry":"../outside.py","api_version":1})");
    write("outside.py", "import cad\n@cad.command('OUTSIDE')\ndef outside(): pass\n");
    EXPECT_THROW(scripts.manage("load", outside), std::runtime_error);
    EXPECT_FALSE(scripts.registered("OUTSIDE"));
    EXPECT_TRUE(scripts.registered("PLATE"));
    EXPECT_THROW(run("import cad\ncad.draw.line((0,0),(1,1))\nraise ValueError('cancel')"), std::runtime_error);
    EXPECT_THROW(run("import cad\ncad.draw.circle((0,0),2)\ntry: cad.draw.circle((1,1),False)\nexcept ValueError: pass"), std::runtime_error);
    EXPECT_EQ(firstDifference(original, session.model()), "");
    EXPECT_FALSE(session.modified());
    const auto log = run(R"PY(import cad
doc = cad.context.active_document
a = cad.draw.line((0,0),(2,0))
cad.retained = a
assert a.end == (2,0)
b = cad.draw.circle((10,5),4)
c = cad.ops.execute("CIRCLE",center=(20,5),radius=3).entity
assert doc.entity(b.id).radius == 4 and c.center == (20,5)
print(len(doc.model_space))
)PY");
    EXPECT_EQ(log, "3");
    EXPECT_TRUE(scripts.execute(*page, {}, "script", root + "/examples/inspect_current.py").contains("CIRCLE"));
    EXPECT_THROW(run("import cad\ncad.ops.execute('UNDO')"), std::runtime_error);
    EXPECT_THROW(run("import cad\nprint(cad.retained.layer)"), std::runtime_error);
    std::vector<Handle> ids;
    for (const auto &entry : session.model().entities)
        ids.push_back(entry.first);
    session.select(ids, false, false);
    const auto before = session.model();
    enter("MOVE_HOLES");
    for (const auto &[id, item] : session.model().entities)
        EXPECT_EQ(item.layer, std::holds_alternative<Circle>(item.geometry) ? L"HOLES" : L"0");
    enter("MOVE_HOLES");
    enter("UNDO");
    EXPECT_EQ(firstDifference(before, session.model()), "");
    enter("UNDO");
    EXPECT_EQ(firstDifference(original, session.model()), "");
}
} // namespace pythonoda
