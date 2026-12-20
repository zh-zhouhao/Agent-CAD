#include "workspace.h"
#include <QApplication>
#include <QDir>
#include <QTemporaryDir>
#include <gtest/gtest.h>

namespace pythonoda
{
// 测试直接运行交付的 .py 和 plugin.json。每个用例都有独立的空白 DWG 和插件注册表。
class PythonExamples : public ::testing::Test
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
    Canvas *page = nullptr;
    const QString root = QString::fromWCharArray(PYTHONODA_TEST_SCRIPT_ROOT);

    void SetUp() override
    {
        window.setAttribute(Qt::WA_DontShowOnScreen);
        window.resize(1580, 980);
        window.addDrawing();
        window.show();
        QApplication::processEvents();
        page = window.current();
    }

    QString script(const QString &name)
    {
        return window.scripts.execute(*page, "script", root + "/examples/" + name + ".py");
    }

    void run(const QString &code)
    {
        window.scripts.console(*page, code, true);
    }

    void checkDrawing(const QString &name)
    {
        auto &session = page->session;
        QTemporaryDir output(QDir::currentPath() + "/example-XXXXXX");
        ASSERT_TRUE(output.isValid());
        const auto path = output.filePath(name + ".dwg").toStdWString();
        session.saveCopy(path);
        EXPECT_EQ(firstDifference(session.model(), oda::Drawing::open(*runtime, path)->snapshot()), "");
        output.setAutoRemove(false);
        QApplication::processEvents();
        ASSERT_TRUE(page->ready());
        EXPECT_TRUE(page->grab().save("example-" + name + ".png"));
    }
};

TEST_F(PythonExamples, ShaftAndFrameRemainSeparateUndoSteps)
{
    auto &s = page->session;
    const auto blank = s.model();
    EXPECT_TRUE(script("stepped_shaft").contains("总长 186"));
    const auto shaft = s.model();
    run(R"PY(
items = cad.context.active_document.model_space
assert [e.radius for e in items if e.type == "CIRCLE"] == [10, 12, 18, 26]
assert [e.measurement for e in items if e.type == "DIMENSION"] == [42,30,54,34,26,186]
assert len([e for e in items if e.type == "POLYLINE" and e.closed]) == 1
)PY");
    EXPECT_TRUE(script("sheet_frame").contains("420 × 297"));
    run(R"PY(
items = cad.context.active_document.model_space
assert any(e.type == "TEXT" and "PO-M-001" in e.text for e in items)
assert any(e.layer == "图框" and e.type == "POLYLINE" and e.points[2] == (420,297) for e in items)
)PY");
    checkDrawing("shaft");
    page->execute("UNDO");
    EXPECT_EQ(firstDifference(shaft, s.model()), "");
    page->execute("UNDO");
    EXPECT_EQ(firstDifference(blank, s.model()), "");
}

TEST_F(PythonExamples, OfficeUsesCountableInsertsAndAvoidsExistingBlockNames)
{
    auto &s = page->session;
    run("doc = cad.context.active_document\nsrc = cad.draw.circle((0,0),5)\ndoc.blocks.define('办公工位',(0,0),[src])\nsrc.delete()");
    const auto before = s.model();
    EXPECT_TRUE(script("office_plan").contains("办公工位_2"));
    EXPECT_EQ(s.model().blocks.at(L"办公工位").references, 0);
    EXPECT_EQ(s.model().blocks.at(L"办公工位_2").references, 4);
    EXPECT_EQ(s.model().blocks.at(L"会议椅").references, 6);
    run(R"PY(
items = doc.model_space
assert len([e for e in items if e.type == "ARC" and abs(e.sweep_angle - 90) < 1e-6]) == 2
assert len([e for e in items if e.type == "POLYLINE" and e.layer == "家具"]) == 1
)PY");
    checkDrawing("office");
    page->execute("UNDO");
    EXPECT_EQ(firstDifference(before, s.model()), "");
}

TEST_F(PythonExamples, ReportsMeasureCurvesAndCheckReversedSegmentsWithoutEditing)
{
    auto &s = page->session;
    EXPECT_TRUE(script("curve_lengths").contains("合计 0 个"));
    EXPECT_TRUE(script("check_geometry").contains("重合对象 0 个"));
    EXPECT_FALSE(s.canUndo());
    run(R"PY(
cad.context.active_document.layers.ensure("复核")
cad.draw.line((0,0),(3,4))
cad.draw.line((3,4),(0,0))
cad.draw.line((0,0),(3,4),layer="复核")
cad.draw.circle((1,1),2)
cad.draw.circle((1,1),2)
cad.draw.arc((2,0),(0,2),(-2,0))
cad.draw.rectangle((5,5),(8,9))
cad.draw.line((0,0),(0.05,0))
cad.draw.text((9,1),"备注")
)PY");
    const auto before = s.model();
    const auto revision = s.revision();
    EXPECT_TRUE(script("check_geometry").contains("多余重合对象 2 个，短线 1 条，跳过 3 个"));
    // 15 + 两个圆的周长 + 半圆弧 + 闭合矩形周长 + 短线。
    auto report = script("curve_lengths");
    EXPECT_TRUE(report.contains("复核  1 个  5.000")) << report.toStdString();
    EXPECT_TRUE(report.contains("合计 8 个，长度 60.466，跳过 1 个")) << report.toStdString();
    s.select({before.entities.begin()->first}, false, false);
    EXPECT_TRUE(script("curve_lengths").contains("合计 1 个，长度 5.000"));
    EXPECT_TRUE(script("check_geometry").contains("多余重合对象 0 个，短线 0 条"));
    EXPECT_EQ(s.revision(), revision);
    EXPECT_EQ(firstDifference(before, s.model()), "");
    page->execute("UNDO");
    EXPECT_FALSE(s.canUndo());
}
} // namespace pythonoda
