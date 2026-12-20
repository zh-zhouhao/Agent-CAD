#include "drawing_template.h"
#include "workspace.h"
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>
#include <gtest/gtest.h>

namespace pythonoda
{
// 不同数据库或撤销后的新分支会分配不同句柄。仅在跨图测试中按新建顺序比较几何与图层。
static ModelSnapshot byCreationOrder(ModelSnapshot model)
{
    auto entities = std::move(model.entities);
    model.entities.clear();
    for (auto &item : entities)
        model.entities.emplace(model.entities.size() + 1, std::move(item.second));
    return model;
}

// 同一宿主进程内复用 ODA 运行环境，每个用例仍创建独立工作区、解释器和图纸。
class DrawingRecorder : public ::testing::Test
{
protected:
    inline static std::unique_ptr<oda::Runtime> runtime;

    static void SetUpTestSuite()
    {
        runtime = std::make_unique<oda::Runtime>();
    }

    static void TearDownTestSuite()
    {
        runtime.reset();
    }

    Workspace window{*runtime};

    void SetUp() override
    {
        window.setAttribute(Qt::WA_DontShowOnScreen);
        window.addDrawing();
        window.show();
        QApplication::processEvents();
    }
};

TEST_F(DrawingRecorder, ReplaysPlateAsOneCommandAndPublishesParameterizedPlugin)
{
    auto *page = window.current();
    auto &s = page->session;
    s.startRecording();
    page->execute("LAYER 外框");
    page->execute("RECTANG 10,20 110,80");
    page->execute("LAYER 孔'位");
    for (const auto *center : {"20,30", "100,30", "20,70", "100,70"})
        page->execute(QString("CIRCLE %1 4").arg(center));
    DrawingTemplate plate(window.scripts, s.stopRecording());
    EXPECT_TRUE(plate.source().contains("cad.draw.polyline"));
    EXPECT_TRUE(plate.source().contains("circle_4 = cad.draw.circle"));
    EXPECT_TRUE(plate.source().contains("diameter=8"));
    EXPECT_FALSE(plate.source().contains("doc.entity("));
    EXPECT_TRUE(plate.targets().isEmpty());
    EXPECT_FALSE(plate.validated());
    QTemporaryDir dir(QDir::currentPath() + "/recording-XXXXXX");
    ASSERT_TRUE(dir.isValid());
    EXPECT_THROW(plate.publish(dir.path(), "PLATE4"), std::logic_error);
    const auto file = dir.filePath("回放 零件.py");
    plate.saveScript(file);
    window.addDrawing();
    auto *other = window.current();
    auto &next = other->session;
    const auto initial = next.model();
    window.scripts.execute(*other, "script", file);
    EXPECT_EQ(firstDifference(byCreationOrder(s.model()), byCreationOrder(next.model())), "");
    other->execute("UNDO");
    EXPECT_EQ(firstDifference(initial, next.model()), "");
    plate.play(*other);
    EXPECT_EQ(firstDifference(byCreationOrder(s.model()), byCreationOrder(next.model())), "");
    other->execute("UNDO");
    EXPECT_THROW(plate.configure({{"diameter", 0}}), std::runtime_error);
    plate.configure({{"insert_x", 200}, {"insert_y", 100}, {"length", 200}, {"height", 120}, {"diameter", 12}});
    EXPECT_FALSE(plate.validated());
    plate.play(*other);
    ASSERT_EQ(next.model().entities.size(), 5u);
    const auto &path = std::get<Polyline>(next.model().entities.begin()->second.geometry);
    ASSERT_EQ(path.points.size(), 4u);
    EXPECT_EQ(path.points[0].x, 200);
    EXPECT_EQ(path.points[2].x, 400);
    EXPECT_EQ(path.points[2].y, 220);
    const auto &circle = std::get<Circle>(next.model().entities.rbegin()->second.geometry);
    EXPECT_EQ(circle.center.x, 380);
    EXPECT_EQ(circle.center.y, 200);
    EXPECT_EQ(circle.radius, 6);
    const auto drawing = dir.filePath("参数化四孔板.dwg").toStdWString();
    next.saveCopy(drawing);
    EXPECT_EQ(firstDifference(next.model(), oda::Drawing::open(*runtime, drawing)->snapshot()), "");
    plate.saveScript(dir.filePath("参数化四孔板.py"));
    EXPECT_THROW(plate.publish(dir.path(), "LINE"), std::runtime_error);
    EXPECT_THROW(plate.publish(dir.path(), "../BAD"), std::invalid_argument);
    auto manifest = plate.publish(dir.path(), "plate4");
    EXPECT_THROW(plate.publish(dir.path(), "PLATE4"), std::invalid_argument);
    window.scripts.manage("load", manifest);
    EXPECT_TRUE(window.scripts.registered("PLATE4"));
    window.addDrawing();
    window.scripts.execute(*window.current(), "command", "PLATE4");
    EXPECT_EQ(firstDifference(byCreationOrder(next.model()), byCreationOrder(window.current()->session.model())), "");
    window.current()->execute("UNDO");
    EXPECT_EQ(firstDifference(initial, window.current()->session.model()), "");
    dir.setAutoRemove(false);
}

TEST_F(DrawingRecorder, BindsExistingObjectsWithoutSourceHandlesAndRollsBackLateErrors)
{
    auto &s = window.current()->session;
    s.execute("CIRCLE 0,0 5");
    s.select({s.model().entities.begin()->first}, false, false);
    s.startRecording();
    s.execute("LAYER 成品");
    s.execute("LINE 1,2 10,2");
    s.execute("MOVE 8,-3");
    s.execute("CHPROP 成品");
    s.execute("RADIUS 7");
    DrawingTemplate job(window.scripts, s.stopRecording());
    ASSERT_EQ(job.targets().size(), 1);
    EXPECT_FALSE(job.source().contains("doc.entity("));
    window.addDrawing();
    auto *dest = window.current();
    auto &other = dest->session;
    other.execute("LINE 4,5 5,5");
    const auto untouched = other.model();
    EXPECT_THROW(job.play(*dest), std::runtime_error);
    other.select({other.model().entities.begin()->first}, false, false);
    EXPECT_THROW(job.play(*dest), std::runtime_error);
    EXPECT_EQ(firstDifference(untouched, other.model()), "");
    other.execute("LAYER 保护");
    other.execute("CIRCLE 30,40 1");
    const auto target = other.model().entities.rbegin()->first;
    other.select({target}, false, false);
    other.execute("LAYLOCK 保护");
    const auto before = other.model();
    const auto revision = other.revision();
    EXPECT_THROW(job.play(*dest), std::runtime_error);
    EXPECT_EQ(firstDifference(before, other.model()), "");
    EXPECT_EQ(other.revision(), revision);
    EXPECT_FALSE(job.validated());
    other.execute("LAYUNLOCK 保护");
    const auto ready = other.model();
    job.play(*dest);
    const auto &edited = other.model().entities.at(target);
    EXPECT_EQ(edited.layer, L"成品");
    const auto &circle = std::get<Circle>(edited.geometry);
    EXPECT_EQ(circle.center.x, 38);
    EXPECT_EQ(circle.center.y, 37);
    EXPECT_EQ(circle.radius, 7);
    other.execute("UNDO");
    EXPECT_EQ(firstDifference(ready, other.model()), "");
}

TEST_F(DrawingRecorder, LocalReferencesFollowCopiesAndAmbiguousSelectionNeedsExplicitOrder)
{
    auto *page = window.current();
    auto &s = page->session;
    s.startRecording();
    s.execute("LINE 0,0 15,0");
    s.select({s.model().entities.begin()->first}, false, false);
    s.execute("MOVE 5,2");
    s.execute("COPY 0,30");
    s.select({s.model().entities.rbegin()->first}, false, false);
    s.execute("LAYER 副本");
    s.execute("CHPROP 副本");
    s.execute("ROTATE 5,32 90");
    DrawingTemplate copies(window.scripts, s.stopRecording());
    EXPECT_TRUE(copies.targets().isEmpty());
    EXPECT_TRUE(copies.source().contains("copy_1.layer"));
    window.addDrawing();
    copies.play(*window.current());
    EXPECT_EQ(firstDifference(byCreationOrder(s.model()), byCreationOrder(window.current()->session.model())), "");

    s.startRecording();
    s.select({s.model().entities.begin()->first}, false, false);
    s.execute("MOVE 1,0");
    s.select({s.model().entities.rbegin()->first}, false, false);
    s.execute("MOVE 0,2");
    DrawingTemplate pair(window.scripts, s.stopRecording());
    ASSERT_TRUE(pair.ambiguous());
    auto &other = window.current()->session;
    const auto first = other.model().entities.begin()->first, second = other.model().entities.rbegin()->first;
    other.select({first, second}, false, false);
    const auto initial = other.model();
    EXPECT_THROW(pair.play(*window.current()), std::runtime_error);
    EXPECT_THROW(pair.play(*window.current(), {0, 0}), std::runtime_error);
    EXPECT_EQ(firstDifference(initial, other.model()), "");
    pair.play(*window.current(), {1, 0});
    EXPECT_EQ(std::get<Line>(other.model().entities.at(first).geometry).start.y, 4);
    EXPECT_EQ(std::get<Line>(other.model().entities.at(second).geometry).start.x, 6);
}
} // namespace pythonoda
