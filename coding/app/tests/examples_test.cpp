#include "workspace/workspace.h"
#include <QApplication>
#include <QAction>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QLineEdit>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <gtest/gtest.h>

namespace agentcad
{
// 测试直接运行交付的 .py 和 plugin.json。每个用例都有独立的空白图纸和插件注册表。
class PythonExamples : public ::testing::Test
{
protected:
    Workspace window;
    Canvas *page = nullptr;
    const QString root = QString::fromWCharArray(AGENTCAD_TEST_SCRIPT_ROOT);

    /// 准备执行 Python 示例所需的空白图纸与桌面会话。
    void SetUp() override
    {
        window.setAttribute(Qt::WA_DontShowOnScreen);
        window.resize(1580, 980);
        window.addDrawing();
        window.show();
        QApplication::processEvents();
        page = window.current();
    }

    /// 在当前图纸运行仓库中的指定示例脚本。
    /// @param name 示例名称，省略 .py。
    QString script(const QString &name)
    {
        return window.scripts.execute(*page, "script", root + "/examples/" + name + ".py");
    }

    /// 向当前图纸的宿主提交一段 Python 代码。
    /// @param code 待执行代码。
    void run(const QString &code)
    {
        window.scripts.console(*page, code, true);
    }

    /// 加载仓库内指定示例插件的清单。
    /// @param directory 插件目录名称。
    void load(const QString &directory)
    {
        window.scripts.manage("load", root + "/plugins/" + directory + "/plugin.json");
    }

    /// 执行已加载插件的命令，可携带参数。
    /// @param name 插件命令名。
    /// @param values 可选的 JSON 参数对象文本。
    QString command(const QString &name, const QString &values = {})
    {
        if (values.isEmpty())
            return window.scripts.execute(*page, "command", name);
        return window.scripts.execute(*page, "parameterized_command", QString(R"({"name":"%1","values":%2})").arg(name, values));
    }

    /// 把示例图纸中全部可见实体加入选集。
    void selectAll()
    {
        std::vector<Handle> ids;
        for (const auto &entry : page->session.model().entities)
            ids.push_back(entry.first);
        page->session.select(ids, false, false);
    }

    /// 保存并重开示例工程，核对内容和可选的额外约束。
    /// @param name 示例的输出文件名。
    /// @param verify 可选的重开工程验证回调。
    void checkDrawing(const QString &name, const std::function<void(occt::Document &)> &verify = {})
    {
        auto &session = page->session;
        QTemporaryDir output(QDir::currentPath() + "/example-XXXXXX");
        ASSERT_TRUE(output.isValid());
        const auto path = output.filePath(name + ".agcad").toStdWString();
        session.saveCopy(path);
        auto reopened = occt::Document::open(path);
        EXPECT_EQ(firstDifference(session.model(), reopened->snapshot()), "");
        if (name == "mounting_plate_3d")
        {
            const auto step = output.filePath(name + ".step").toStdWString();
            session.exportStep(step);
            auto exchange = occt::Document::open(step);
            auto data = exchange->snapshot();
            ASSERT_EQ(data.entities.size(), 1u);
            const auto &plate = std::get<SolidInfo>(data.entities.begin()->second.geometry);
            ASSERT_TRUE(plate.volume);
            EXPECT_NEAR(*plate.volume, 96000 - 640 * pi, 1e-4);
            if (verify)
                verify(*exchange);
        }
        if (verify)
            verify(*reopened);
        output.setAutoRemove(false);
        session.select({}, false, false);
        page->refresh();
        QApplication::processEvents();
        ASSERT_TRUE(page->ready());
        EXPECT_TRUE(page->grab().save("example-" + name + ".png"));
    }
};

/// 使用交付的脚本查询真实宿主中的实体，运行前后选集与历史保持不变。
TEST_F(PythonExamples, ChecksSelectedPartsWithoutEditing)
{
    page->execute("BOX 0,0,0 20 10 5");
    page->execute("BOX 25,0,0 10 10 5");
    selectAll();
    const auto revision = page->session.revision();
    const auto result = script("inspect_solids_3d");
    EXPECT_TRUE(result.contains("最小间距 5 mm"));
    EXPECT_TRUE(result.contains("表面积 700 mm²"));
    EXPECT_EQ(page->session.revision(), revision);
    EXPECT_EQ(page->session.selection().size(), 2u);
}

/// 验证三维安装板示例在一条命令中提交全部编辑。
TEST_F(PythonExamples, SolidMountingPlateRunsAsOneCommand)
{
    auto &s = page->session;
    const auto blank = s.model();
    EXPECT_TRUE(script("mounting_plate_3d").contains("四孔安装板"));
    ASSERT_EQ(s.model().entities.size(), 1u);
    EXPECT_FALSE(page->topView());
    run(R"PY(
plate, = cad.context.active_document.model_space
assert plate.type == "3DSOLID" and not plate.planar
assert abs(plate.bounds3d[1][2] - 10) < 1e-6
assert plate.volume is None or abs(plate.volume - (96000 - 640 * __import__("math").pi)) < 1e-4
)PY");
    const auto revision = s.revision();
    page->execute("SHADE");
    ASSERT_TRUE(page->ready());
    ASSERT_TRUE(page->grab().save("occt-shaded.png"));
    ASSERT_TRUE(window.findChild<QAction *>("action.step")->isEnabled());
    EXPECT_EQ(revision, s.revision());
    checkDrawing("mounting_plate_3d",
                 // 在重新打开的图纸上用圆柱探针逐一验证通孔。
                 // 参数 reopened 为重开的测试文档。
                 [](occt::Document &reopened)
                 {
                     // 仅在重开后的内存副本上放入探针，不保存。没有质量属性时仍可核对每个通孔。
                     const auto model = reopened.snapshot();
                     ASSERT_EQ(model.entities.size(), 1u);
                     const auto plate = model.entities.begin()->first;
                     // 在重开图纸上放入圆柱探针并检查是否与工件相交。
                     // 参数 x 为探针轴心的 X 坐标，y 为探针轴心的 Y 坐标。
                     auto probe = [&](double x, double y)
                     {
                         const auto tool = reopened.apply({AddSolid{Cylinder{{x, y, -1}, 3.9, 12}, L"0"}}).front();
                         return reopened.interferes(plate, tool);
                     };
                     EXPECT_TRUE(probe(60, 40));
                     for (double x : {12.0, 108.0})
                         for (double y : {12.0, 68.0})
                             EXPECT_FALSE(probe(x, y)) << "x=" << x << " y=" << y;
                 });
    page->execute("UNDO");
    EXPECT_EQ(firstDifference(blank, s.model()), "");
    page->execute("REDO");
    EXPECT_EQ(s.model().entities.size(), 1u);
}

/// 验证轴和框架示例各自形成独立撤销步骤。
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

/// 验证办公室示例使用可计数的块参照并避免占用已有定义名。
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

/// 验证插件可统计、测量和检查反向线段，保留源图数据。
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

/// 验证法兰先校验节圆、孔数和原点再开始绘制。
TEST_F(PythonExamples, FlangeValidatesPitchHoleCountAndOriginBeforeDrawing)
{
    auto &s = page->session;
    load("flange");
    const auto blank = s.model();
    // 以固定外径与孔径运行法兰示例命令，便于比较孔阵列参数。
    // 参数 pcd 为孔分布圆直径，count 为孔数量。
    auto make = [&](int pcd, double count)
    {
        return command("FLANGE", QString(R"({"x":30,"y":-10,"outer":160,"bore":64,"pitch":%1,"hole":14,"count":%2,"angle":90})").arg(pcd).arg(count));
    };
    EXPECT_THROW(make(78, 6), std::runtime_error);
    EXPECT_THROW(make(146, 6), std::runtime_error);
    EXPECT_THROW(make(120, 32), std::runtime_error);
    EXPECT_THROW(make(120, 6.5), std::runtime_error);
    EXPECT_FALSE(s.canUndo());
    EXPECT_EQ(firstDifference(blank, s.model()), "");
    EXPECT_TRUE(make(120, 6).contains("6 × Ø14"));
    run(R"PY(
items = cad.context.active_document.model_space
holes = [e for e in items if e.layer == "螺栓孔"]
assert len(holes) == 6, [(e.type, e.layer) for e in items]
assert all(abs(e.radius - 7) < 1e-9 for e in holes), [e.radius for e in holes]
assert abs(holes[0].center[0] - 30) < 1e-8 and abs(holes[0].center[1] - 50) < 1e-8
assert all(abs((e.center[0]-30)**2 + (e.center[1]+10)**2 - 3600) < 1e-6 for e in holes)
assert len([e for e in items if e.type == "ARC"]) == 6
assert sorted(round(e.measurement) for e in items if e.type == "DIMENSION") == [64,160]
)PY");
    page->execute("UNDO");
    EXPECT_EQ(firstDifference(blank, s.model()), "");
    // 校验后面的图层失败，前面几次 ensure 创建的新层也必须回滚。
    run("cad.context.active_document.layers.ensure('法兰标注').locked = True");
    const auto locked = s.model();
    EXPECT_THROW(command("FLANGE"), std::runtime_error);
    EXPECT_EQ(firstDifference(locked, s.model()), "");
}

/// 验证孔位插件筛选完整法兰，并能撤销操作而保留零件几何。
TEST_F(PythonExamples, HoleCommandsFilterACompleteFlangeAndUndoWithoutChangingThePart)
{
    auto &s = page->session;
    load("flange");
    load("hole_tools");
    ASSERT_TRUE(window.scripts.registered("CENTERMARKS"));
    ASSERT_TRUE(window.scripts.registered("HOLETABLE"));
    window.scripts.manage("disable", "agentcad.hole_tools");
    EXPECT_FALSE(window.scripts.registered("CENTERMARKS"));
    EXPECT_FALSE(window.scripts.registered("HOLETABLE"));
    EXPECT_TRUE(window.scripts.registered("FLANGE"));
    load("hole_tools");
    EXPECT_TRUE(command("CENTERMARKS").contains("请先选择"));
    EXPECT_TRUE(command("HOLETABLE").contains("请先选择"));
    EXPECT_FALSE(s.canUndo());
    // 从 CAD 命令栏打开实际参数窗口。先取消一次，确认取消不创建图层或撤销记录。
    auto *input = window.findChild<QLineEdit *>("command");
    ASSERT_NE(input, nullptr);
    int prompts = 0;
    QTimer answer;
    QObject::connect(&answer, &QTimer::timeout, &window,
                     // 由定时器检查法兰参数表单，第二次弹出时核对字段并保存测试截图。
                     [&]
                     {
                         auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                         if (!dialog || dialog->objectName() != "commandParameters")
                             return;
                         if (++prompts != 2)
                         {
                             dialog->reject();
                             return;
                         }
                         EXPECT_EQ(dialog->findChildren<QLineEdit *>().size(), 8);
                         auto *count = dialog->findChild<QLineEdit *>("parameter.count");
                         EXPECT_TRUE(count && count->text() == "8");
                         EXPECT_TRUE(dialog->grab().save("example-flange-parameters.png"));
                         dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
                     });
    answer.start(15);
    input->setText("flange");
    QTest::keyClick(input, Qt::Key_Return);
    EXPECT_FALSE(s.canUndo());
    input->setText("FLANGE");
    QTest::keyClick(input, Qt::Key_Return);
    answer.stop();
    ASSERT_EQ(prompts, 2);
    ASSERT_TRUE(s.canUndo());
    const auto flange = s.model();
    selectAll();
    // 用固定孔径和延伸量运行中心标记示例命令。
    auto mark = [&] { return command("CENTERMARKS", R"({"diameter":14,"extra":2})"); };
    EXPECT_TRUE(mark().contains("新增 16 条"));
    const auto marked = s.model();
    const auto revision = s.revision();
    EXPECT_TRUE(mark().contains("新增 0 条"));
    EXPECT_EQ(s.revision(), revision);
    EXPECT_TRUE(command("HOLETABLE", R"({"diameter":14,"x":110,"y":80,"height":3.5})").contains("8 行"));
    run(R"PY(
items = cad.context.active_document.model_space
lines = [e for e in items if e.layer == "孔中心线"]
assert len(lines) == 16
assert all(abs(abs(e.end[0] - e.start[0]) + abs(e.end[1] - e.start[1]) - 18) < 1e-7 for e in lines)
cells = [e.text for e in items if e.layer == "孔位表" and e.type == "TEXT"]
assert cells.count("14.000") == 8 and "-22.961" in cells and "55.433" in cells
assert cells[6:9] == ["-22.961", "55.433", "14.000"]
)PY");
    checkDrawing("flange");
    page->execute("UNDO");
    EXPECT_EQ(firstDifference(marked, s.model()), "");
    page->execute("UNDO");
    EXPECT_EQ(firstDifference(flange, s.model()), "");
    page->execute("UNDO");
    EXPECT_FALSE(s.canUndo());
}

/// 验证同心圆共用标记，已有反向线段受到保留。
TEST_F(PythonExamples, ConcentricCirclesShareAMarkAndExistingReverseLinesAreKept)
{
    load("hole_tools");
    run(R"PY(
cad.context.active_document.layers.ensure("孔中心线")
cad.draw.circle((4,2),1)
cad.draw.circle((4,2),3)
cad.draw.line((9,2),(-1,2),layer="孔中心线")
)PY");
    selectAll();
    const auto original = page->session.model();
    EXPECT_THROW(command("CENTERMARKS", R"({"diameter":-1,"extra":2})"), std::runtime_error);
    EXPECT_TRUE(command("CENTERMARKS").contains("新增 1 条"));
    run("assert cad.context.active_document.model_space[-1].end == (4,7)");
    page->execute("UNDO");
    EXPECT_EQ(firstDifference(original, page->session.model()), "");
}

/// 验证网格以列中心定位，拒绝相互重叠的列。
TEST_F(PythonExamples, GridUsesColumnCentersAndRejectsOverlappingColumns)
{
    auto &s = page->session;
    const auto blank = s.model();
    load("column_grid");
    const auto schema = window.scripts.manage("command_parameters", "COLUMNGRID");
    EXPECT_TRUE(schema.contains("柱宽（W）") && schema.contains("柱高（H）"));
    // 用固定布置间距运行柱网示例命令。
    // 参数 columns 为柱网列数，width 为柱宽。
    auto make = [&](double columns, int width)
    {
        return command("COLUMNGRID",
                       QString(R"({"x":-50,"y":20,"columns":%1,"rows":2,"dx":100,"dy":80,"width":%2,"height":10})").arg(columns).arg(width));
    };
    EXPECT_THROW(make(2.5, 10), std::runtime_error);
    EXPECT_THROW(make(2, 100), std::runtime_error);
    EXPECT_FALSE(s.canUndo());
    EXPECT_TRUE(make(3, 20).contains("共 6 根柱"));
    run(R"PY(
cols = [e for e in cad.context.active_document.model_space if e.layer == "矩形柱"]
assert len(cols) == 6 and all(e.closed for e in cols)
assert {e.points[0] for e in cols} == {(x,y) for x in (-60,40,140) for y in (15,95)}
)PY");
    page->execute("UNDO");
    EXPECT_EQ(firstDifference(blank, s.model()), "");
    EXPECT_TRUE(command("COLUMNGRID").contains("共 20 根柱"));
    run(R"PY(
items = cad.context.active_document.model_space
assert sorted(e.text for e in items if e.type == "TEXT") == list("12345ABCD")
assert len([e for e in items if e.layer == "定位轴线"]) == 9
)PY");
    checkDrawing("grid");
    page->execute("UNDO");
    EXPECT_EQ(firstDifference(blank, s.model()), "");
}

/// 验证块工具按空间顺序统计和标记直接插入的块。
TEST_F(PythonExamples, BlockToolsCountAndLabelDirectInsertsInSpatialOrder)
{
    auto &s = page->session;
    load("block_tools");
    EXPECT_TRUE(command("BLOCKTAG").contains("请先选择"));
    EXPECT_FALSE(s.canUndo());
    script("office_plan");
    const auto office = s.model();
    const auto revision = s.revision();
    auto counts = command("BLOCKCOUNT");
    EXPECT_TRUE(counts.contains("办公工位 / 家具 / 4") && counts.contains("会议椅 / 家具 / 6"));
    s.select({office.entities.begin()->first}, false, false);
    EXPECT_TRUE(command("BLOCKCOUNT").contains("直接参照 0 个"));
    EXPECT_EQ(s.revision(), revision);
    selectAll();
    EXPECT_THROW(command("BLOCKTAG", R"({"start":1.5,"height":125,"dx":-140,"dy":470})"), std::runtime_error);
    EXPECT_TRUE(command("BLOCKTAG").contains("B01 至 B10"));
    run(R"PY(
labels = {e.text:e.position for e in cad.context.active_document.model_space if e.layer == "块编号"}
assert len(labels) == 10
assert labels["B01"] == (1710,5570) and labels["B02"] == (4110,5570)
assert labels["B10"] == (9280,3170)
)PY");
    const auto tagged = s.model();
    EXPECT_THROW(command("BLOCKTAG"), std::runtime_error);
    EXPECT_EQ(firstDifference(tagged, s.model()), "");
    checkDrawing("tagged");
    page->execute("UNDO");
    EXPECT_EQ(firstDifference(office, s.model()), "");
    page->execute("UNDO");
    EXPECT_FALSE(s.canUndo());
}
} // namespace agentcad
