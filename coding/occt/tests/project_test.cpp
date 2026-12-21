#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <gtest/gtest.h>
#include <agentcad/occt/viewport.h>
#include <agentcad/storage/drawing_source.h>
#include <agentcad/storage/publish_copy.h>

namespace agentcad::occt
{
namespace
{
/// 验证 STEP 交换保留通孔与独立实体，并保留原工程内容。
TEST(OcctProject, ExchangesThroughHolesAndDistinctBodiesWithoutChangingProject)
{
    QTemporaryDir dir;
    auto doc = std::make_unique<Document>();
    const auto ids = doc->apply({AddSolid{Box{{}, 120, 80, 10}, L"0"}, AddSolid{Cylinder{{12, 12, -1}, 4, 12}, L"0"},
                                 AddSolid{Sphere{{150, 0, 0}, 5}, L"0"}, AddText{{{2, 3}, L"只在工程中", 3}, L"0"}});
    doc->apply({CombineSolids{ids[0], ids[1], BooleanKind::Subtract}});
    auto saved = doc->snapshot();
    const auto path = dir.filePath("中文 板.agcad").toStdWString();
    doc->saveAs(path);
    const auto step = dir.filePath("实体 交换.stp").toStdWString();
    EXPECT_THROW(doc->saveAs(step), std::invalid_argument);
    EXPECT_THROW(doc->saveCopy(step), std::invalid_argument);
    EXPECT_THROW(doc->exportStep(dir.filePath("误用.agcad").toStdWString()), std::invalid_argument);
    doc->exportStep(step);
    EXPECT_THROW(doc->exportStep(step), storage::PublishError);
    EXPECT_EQ(doc->path(), std::filesystem::path(path));
    EXPECT_EQ(firstDifference(saved, doc->snapshot()), "");
    auto copy = Document::open(step);
    EXPECT_FALSE(copy->hasWorkingFile());
    auto m = copy->snapshot();
    ASSERT_EQ(m.entities.size(), 2u);
    Handle plate = 0;
    for (const auto &[id, e] : m.entities)
    {
        auto v = *std::get<SolidInfo>(e.geometry).volume;
        if (v > 1000)
        {
            plate = id;
            EXPECT_NEAR(v, 96000 - 160 * pi, 1e-4);
        }
        else
            EXPECT_NEAR(v, 500 * pi / 3, 1e-4);
    }
    ASSERT_TRUE(plate);
    const auto probes = copy->apply({AddSolid{Cylinder{{12, 12, -1}, 3.99, 12}, L"0"}, AddSolid{Cylinder{{60, 40, -1}, 3.99, 12}, L"0"}});
    EXPECT_FALSE(copy->interferes(plate, probes[0]));
    EXPECT_TRUE(copy->interferes(plate, probes[1]));
    auto again = Document::open(path);
    EXPECT_EQ(firstDifference(saved, again->snapshot()), "");
}

/// 验证扩展名不符、损坏和截断的文件被拒绝。
TEST(OcctProject, RefusesWrongExtensionDamagedAndTruncatedFiles)
{
    QTemporaryDir dir;
    auto d = std::make_unique<Document>();
    d->apply({AddLine{{{0, 0}, {3, 4}}, L"0"}});
    EXPECT_THROW(d->saveAs(dir.filePath("误用.txt").toStdWString()), storage::PublishError);
    EXPECT_THROW(d->exportStep(dir.filePath("仅二维.step").toStdWString()), std::invalid_argument);
    EXPECT_TRUE(QDir(dir.path()).entryList(QDir::Files).empty());
    const auto file = dir.filePath("手柄.agcad");
    d->saveCopy(file.toStdWString());
    // 有效工程改错后缀也不能直接打开。备份允许读取，但必须通过同一套工程校验。
    const auto wrong = dir.filePath("错误.txt");
    ASSERT_TRUE(QFile::copy(file, wrong));
    EXPECT_THROW(Document::open(wrong.toStdWString()), std::invalid_argument);
    QFile f(file);
    ASSERT_TRUE(f.open(QIODevice::ReadWrite));
    ASSERT_TRUE(f.seek(45));
    ASSERT_EQ(f.write("!"), 1);
    f.close();
    EXPECT_THROW(Document::open(file.toStdWString()), std::runtime_error);
    ASSERT_TRUE(f.open(QIODevice::ReadWrite));
    ASSERT_TRUE(f.resize(37));
    f.close();
    EXPECT_THROW(Document::open(file.toStdWString()), std::runtime_error);
    const auto damaged = dir.filePath("损坏.bak");
    ASSERT_TRUE(QFile::copy(file, damaged));
    EXPECT_THROW(Document::open(damaged.toStdWString()), std::runtime_error);
}

/// 验证重开工程保留块几何，并可生成消隐视图。
TEST(OcctProject, HiddenLineAndBlockGeometrySurviveReload)
{
    QTemporaryDir dir;
    auto doc = std::make_unique<Document>();
    auto line = doc->apply({AddLine{{{1, 1}, {20, 1}}, L"0"}}).front();
    doc->apply({DefineBlock{L"基准", {1, 1}, {line}}, EraseEntity{line}, InsertBlock{L"基准", {80, 0}, 2, pi / 2, L"0"}});
    const auto parts = doc->apply({AddSolid{Box{{}, 40, 30, 10}, L"0"}, AddSolid{Cylinder{{10, 10, -1}, 3, 12}, L"0"}});
    doc->apply({CombineSolids{parts[0], parts[1], BooleanKind::Subtract}});
    // 按指定显示方式生成等轴测视图，核对拾取后返回渲染图像。
    // 参数 d 为用于渲染的文档，hide 为是否启用隐藏线处理。
    auto frame = [](Document &d, bool hide)
    {
        Viewport view(d);
        view.resize(800, 600);
        view.orient(ViewAngles::isometric(), hide);
        view.fit();
        const auto hit = view.project({80, 20}).toPoint();
        EXPECT_EQ(view.select(hit - QPoint(2, 2), hit + QPoint(2, 2), true).size(), 1u);
        return view.render();
    };
    auto visible = frame(*doc, true);
    EXPECT_FALSE(visible == frame(*doc, false));
    const auto file = dir.filePath("重开.agcad").toStdWString();
    doc->saveCopy(file);
    auto copy = Document::open(file);
    EXPECT_TRUE(visible == frame(*copy, true));
}

/// 验证圆心可用作圆的向内偏移侧点。
TEST(OcctProject, CircleCenterIsAValidOffsetSide)
{
    auto doc = std::make_unique<Document>();
    const auto id = doc->apply({AddCircle{{{15, 8}, 5}, L"0"}}).front();
    auto preview = doc->previewCurve(OffsetEntity{id, 2, Point3d{15, 8}});
    ASSERT_EQ(preview.size(), 1u);
    EXPECT_DOUBLE_EQ(std::get<Circle>(preview.front().geometry).radius, 3);
    EXPECT_EQ(doc->snapshot().entities.size(), 1u);
}

/// 验证着色后的拾取可穿过孔洞并优先命中前层表面。
TEST(OcctProject, ShadedSelectionLooksThroughHolesAndRespectsDepth)
{
    auto doc = std::make_unique<Document>();
    auto ids = doc->apply(
        {AddSolid{Box{{}, 100, 100, 10}, L"0"}, AddSolid{Cylinder{{50, 50, -1}, 15, 12}, L"0"}, AddSolid{Box{{0, 0, -10}, 100, 100, 5}, L"0"}});
    doc->apply({CombineSolids{ids[0], ids[1], BooleanKind::Subtract}});
    const auto before = doc->snapshot();
    Viewport view(*doc);
    view.resize(720, 480);
    view.setShaded(true);
    view.fit();
    ASSERT_FALSE(view.render().isNull());
    // 投影模型点，并对其附近的像素范围执行框选。
    // 参数 point 为框选中心对应的模型点。
    auto pick = [&](Point3d point)
    {
        auto p = view.project(point).toPoint();
        return view.select(p - QPoint(2, 2), p + QPoint(2, 2), true);
    };
    EXPECT_EQ(pick({20, 20}), std::vector<Handle>{ids[0]});
    EXPECT_EQ(pick({50, 50}), std::vector<Handle>{ids[2]});
    EXPECT_EQ(firstDifference(before, doc->snapshot()), "");
    doc->apply({EraseEntity{ids[2]}});
    ASSERT_FALSE(view.render().isNull());
    EXPECT_TRUE(pick({50, 50}).empty());
    EXPECT_TRUE(doc->undo());
    EXPECT_EQ(firstDifference(before, doc->snapshot()), "");
}

/// 验证仅接触无体积干涉，失败事务已分配的句柄不会复用。
TEST(OcctProject, TouchingIsNotInterferenceAndRolledBackIdsAreNotReused)
{
    auto doc = std::make_unique<Document>();
    auto ids = doc->apply({AddSolid{Box{{}, 4, 5, 1}, L"0"}, AddSolid{Box{{0, 0, 1}, 4, 5, 1}, L"0"}});
    EXPECT_FALSE(doc->interferes(ids[0], ids[1]));
    auto before = doc->snapshot();
    EXPECT_THROW(doc->apply({CombineSolids{ids[0], ids[1], BooleanKind::Intersect}}), std::invalid_argument);
    EXPECT_EQ(firstDifference(before, doc->snapshot()), "");
    EXPECT_TRUE(doc->undo());
    auto next = doc->apply({AddSolid{Sphere{{}, 5}, L"0"}}).front();
    EXPECT_GT(next, ids[1]);
    EXPECT_FALSE(doc->redo());
}
} // namespace
} // namespace agentcad::occt
