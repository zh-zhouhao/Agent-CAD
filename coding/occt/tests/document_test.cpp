#include <QFile>
#include <QTemporaryDir>
#include <agentcad/occt/document.h>
#include <agentcad/storage/drawing_source.h>
#include <future>
#include <gtest/gtest.h>

namespace agentcad::occt
{
namespace
{
const std::vector<Edit> drawingBatch{CreateLayer{L"轮廓"}, AddLine{{{0, 0}, {120, 0}}, L"轮廓"}, AddCircle{{{60, 30}, 12.5}, L"轮廓"}};

/// 原生几何测量应区分实际间距、接触和包含，且不写入历史。
TEST(OcctDocument, MeasuresSolidTopologyAndClearanceWithoutEdits)
{
    Document doc;
    const auto ids = doc.apply({AddSolid{Box{{1, 2, 3}, 10, 20, 30}, L"0"},
                                AddSolid{Sphere{{17, 12, 18}, 2}, L"0"},
                                AddSolid{Sphere{{13, 12, 18}, 2}, L"0"},
                                AddSolid{Sphere{{6, 12, 18}, 2}, L"0"},
                                AddCircle{{{0, 0}, 2}, L"0"},
                                SetLayerFlag{L"0", LayerFlag::Locked, true}});
    const auto info = doc.inspectSolid(ids[0]);
    EXPECT_TRUE(info.valid);
    EXPECT_EQ(info.solids, 1);
    EXPECT_EQ(info.faces, 6);
    EXPECT_EQ(info.edges, 12);
    EXPECT_EQ(info.vertices, 8);
    EXPECT_NEAR(info.area, 2200, 1e-6);
    EXPECT_NEAR(info.volume, 6000, 1e-6);
    EXPECT_NEAR(info.centroid.x, 6, 1e-7);
    EXPECT_NEAR(info.centroid.y, 12, 1e-7);
    EXPECT_NEAR(info.centroid.z, 18, 1e-7);
    const auto gap = doc.clearance(ids[0], ids[1]);
    EXPECT_NEAR(gap.distance, 4, 1e-6);
    EXPECT_NEAR(gap.first.x, 11, 1e-6);
    EXPECT_NEAR(gap.second.x, 15, 1e-6);
    EXPECT_NEAR(doc.clearance(ids[0], ids[2]).distance, 0, 1e-6);
    EXPECT_FALSE(doc.interferes(ids[0], ids[2]));
    EXPECT_NEAR(doc.clearance(ids[0], ids[3]).distance, 0, 1e-6);
    EXPECT_TRUE(doc.interferes(ids[0], ids[3]));
    EXPECT_THROW((void)doc.clearance(ids[0], ids[0]), std::invalid_argument);
    EXPECT_THROW((void)doc.inspectSolid(ids[4]), std::invalid_argument);
    EXPECT_THROW((void)doc.clearance(ids[4], ids[1]), std::invalid_argument);
    ASSERT_TRUE(doc.undo());
    EXPECT_TRUE(doc.snapshot().entities.empty());
}

/// 验证多种实体的接续建模、工程往返与失败回滚。
TEST(OcctDocument, SolidModelingRoundtripAndRollback)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const auto file = dir.filePath("空间零件.agcad").toStdWString();
    auto doc = std::make_unique<Document>();
    auto ids = doc->apply({CreateLayer{L"零件"}, AddSolid{Box{{1, 2, 3}, 40, 30, 10}, L"零件"}, AddSolid{Cylinder{{10, 10, 2}, 3, 12}, L"零件"},
                           AddSolid{Sphere{{60, 5, -1}, 4}, L"0"}});
    auto initial = doc->snapshot();
    // 从当前文档快照读取实体的测量信息。
    // 参数 id 为三维实体句柄。
    auto solid = [&](Handle id) { return std::get<SolidInfo>(doc->snapshot().entities.at(id).geometry); };
    ASSERT_TRUE(solid(ids[1]).extents);
    ASSERT_TRUE(solid(ids[2]).extents && solid(ids[3]).extents);
    EXPECT_NEAR(solid(ids[1]).extents->minimum.x, 1, 1e-6);
    EXPECT_NEAR(solid(ids[2]).extents->minimum.z, 2, 1e-6);
    EXPECT_NEAR(solid(ids[3]).extents->maximum.z, 3, 1e-6);
    EXPECT_TRUE(doc->interferes(ids[1], ids[2]));
    EXPECT_FALSE(doc->interferes(ids[1], ids[3]));
    EXPECT_THROW((void)doc->interferes(ids[1], ids[1]), std::invalid_argument);
    EXPECT_THROW(doc->apply({CombineSolids{ids[1], ids[1], BooleanKind::Subtract}}), std::invalid_argument);
    EXPECT_THROW(doc->apply({CombineSolids{ids[1], ids[3], BooleanKind::Subtract}}), std::invalid_argument);
    EXPECT_TRUE(firstDifference(initial, doc->snapshot()).empty());
    EXPECT_EQ(doc->apply({CombineSolids{ids[1], ids[2], BooleanKind::Subtract}}).front(), ids[1]);
    // 偏心通孔会改变质心，孔壁面积必须计入表面积。
    const auto drilled = doc->inspectSolid(ids[1]);
    EXPECT_NEAR(drilled.area, 3800 + 42 * pi, 1e-5);
    EXPECT_GT(drilled.centroid.x, 21);
    EXPECT_EQ(doc->snapshot().entities.count(ids[2]), 0u);
    if (auto volume = solid(ids[1]).volume)
        EXPECT_NEAR(*volume, 12000 - 90 * pi, 1e-5);
    ASSERT_TRUE(doc->undo());
    EXPECT_EQ(firstDifference(initial, doc->snapshot()), "");
    EXPECT_TRUE(doc->interferes(ids[1], ids[2]));
    EXPECT_THROW(doc->apply({CombineSolids{ids[1], ids[3], BooleanKind::Subtract}}), std::invalid_argument);
    ASSERT_TRUE(doc->redo());
    auto cut = doc->snapshot();
    EXPECT_THROW(doc->atomic(
                     // 在同一次事务中移动实体并尝试求交，用于验证失败时回滚前一笔编辑。
                     [&]
                     {
                         doc->apply({MoveEntity{ids[1], {1, 1, 1}}});
                         doc->apply({CombineSolids{ids[1], ids[3], BooleanKind::Intersect}});
                     }),
                 std::exception);
    EXPECT_EQ(firstDifference(cut, doc->snapshot()), "");
    auto copy = doc->apply({CopyEntity{ids[1], {0, 0, 25}}}).front();
    ASSERT_TRUE(solid(copy).extents);
    EXPECT_NEAR(solid(copy).extents->minimum.z, 28, 1e-6);
    doc->apply({RotateSolid{copy, {0, 2, 28}, {1, 2, 28}, 90}});
    const auto rotated = solid(copy);
    ASSERT_TRUE(rotated.extents);
    EXPECT_NEAR(rotated.extents->maximum.z, 58, 1e-6);
    EXPECT_NEAR(rotated.extents->minimum.y, -8, 1e-6);
    doc->saveCopy(file);
    auto reopened = Document::open(file);
    EXPECT_EQ(firstDifference(doc->snapshot(), reopened->snapshot()), "");
    // 切孔前后外包尺寸完全相同，部分建模器不提供体积。用两根探针检查孔内和板材实体内。
    const auto probes = reopened->apply({AddSolid{Cylinder{{10, 10, 2}, 2.9, 12}, L"0"}, AddSolid{Cylinder{{25, 10, 2}, 2.9, 12}, L"0"}});
    EXPECT_FALSE(reopened->interferes(ids[1], probes[0]));
    EXPECT_TRUE(reopened->interferes(ids[1], probes[1]));
    reopened->apply({SetLayerFlag{L"零件", LayerFlag::Locked, true}});
    EXPECT_TRUE(reopened->interferes(ids[1], probes[1]));
    EXPECT_THROW(reopened->apply({CombineSolids{ids[1], probes[1], BooleanKind::Subtract}}), std::invalid_argument);
}

/// 验证围绕世界包围盒缩放时保持拓扑、结果范围和历史。
TEST(OcctDocument, ScalesAroundWorldBoundsPreservingTopologyAndHistory)
{
    QTemporaryDir dir;
    auto doc = std::make_unique<Document>();
    const auto ids = doc->apply({AddSolid{Box{{10, 20, 30}, 40, 20, 10}, L"0"}, AddSolid{Cylinder{{30, 30, 27}, 4, 20}, L"0"}});
    doc->apply({CombineSolids{ids[0], ids[1], BooleanKind::Subtract}});
    const auto original = doc->snapshot();
    const auto target = ids[0];
    EXPECT_THROW(doc->apply({ScaleSolid{target, {0, 1, 1}}}), std::invalid_argument);
    EXPECT_THROW(doc->apply({ScaleSolid{target, {1, 1, 1e-10}}}), std::invalid_argument);
    EXPECT_EQ(firstDifference(original, doc->snapshot()), "");
    doc->apply({ScaleSolid{target, {2, 1, .5}}});
    const auto scaled = doc->snapshot();
    const auto &body = std::get<SolidInfo>(scaled.entities.at(target).geometry);
    ASSERT_TRUE(body.extents && body.volume);
    EXPECT_NEAR(body.extents->center().x, 30, 1e-5);
    EXPECT_NEAR(body.extents->center().z, 35, 1e-5);
    EXPECT_NEAR(body.extents->size().x, 80, 1e-5);
    EXPECT_NEAR(body.extents->size().z, 5, 1e-5);
    EXPECT_NEAR(*body.volume, 8000 - 160 * pi, 1e-3);
    ASSERT_TRUE(doc->undo());
    EXPECT_EQ(firstDifference(original, doc->snapshot()), "");
    ASSERT_TRUE(doc->redo());
    const auto path = dir.filePath("编辑后.agcad").toStdWString();
    doc->saveCopy(path);
    auto reopened = Document::open(path);
    EXPECT_EQ(firstDifference(scaled, reopened->snapshot()), "");
    // 非等比变换可能产生样条曲面。STEP 交换也必须保留体积，且不能改变原工程。
    const auto step = dir.filePath("椭圆孔.step").toStdWString();
    reopened->exportStep(step);
    const auto exchange = Document::open(step)->snapshot();
    ASSERT_EQ(exchange.entities.size(), 1u);
    const auto &result = std::get<SolidInfo>(exchange.entities.begin()->second.geometry);
    ASSERT_TRUE(result.volume);
    EXPECT_NEAR(*result.volume, *body.volume, .01);
    EXPECT_EQ(firstDifference(scaled, reopened->snapshot()), "");
    const auto probe = reopened->apply({AddSolid{Cylinder{{30, 30, 30}, 3, 10}, L"0"}}).front();
    EXPECT_FALSE(reopened->interferes(target, probe));
    reopened->apply({SetLayerFlag{L"0", LayerFlag::Locked, true}});
    EXPECT_THROW(reopened->apply({ScaleSolid{target, {2, 2, 2}}}), std::invalid_argument);
}

/// 验证事务内的并集和交集基于前序修改后的模型。
TEST(OcctDocument, UnionAndIntersectionRespectPreviousBatchEdits)
{
    auto doc = std::make_unique<Document>();
    const auto ids = doc->apply({AddSolid{Box{{0, 0, 0}, 10, 10, 10}, L"0"}, AddSolid{Box{{15, 2, 2}, 10, 5, 5}, L"0"}});
    ASSERT_FALSE(doc->interferes(ids[0], ids[1]));
    doc->apply({MoveEntity{ids[1], {-10, 0, 0}}, CombineSolids{ids[0], ids[1], BooleanKind::Intersect}});
    auto model = doc->snapshot();
    ASSERT_EQ(model.entities.size(), 1u);
    auto result = std::get<SolidInfo>(model.entities.at(ids[0]).geometry);
    ASSERT_TRUE(result.extents);
    EXPECT_NEAR(result.extents->minimum.x, 5, 1e-6);
    EXPECT_NEAR(result.extents->maximum.x, 10, 1e-6);
    if (result.volume)
        EXPECT_NEAR(*result.volume, 125, 1e-5);
    ASSERT_TRUE(doc->undo());
    doc->apply({MoveEntity{ids[1], {-10, 0, 0}}, CombineSolids{ids[0], ids[1], BooleanKind::Unite}});
    model = doc->snapshot();
    ASSERT_EQ(model.entities.size(), 1u);
    result = std::get<SolidInfo>(model.entities.at(ids[0]).geometry);
    ASSERT_TRUE(result.extents);
    EXPECT_NEAR(result.extents->maximum.x, 15, 1e-6);
    if (result.volume)
        EXPECT_NEAR(*result.volume, 1125, 1e-5);
}

/// 验证拉伸采用有符号高度，并保留原平面轮廓。
TEST(OcctDocument, ExtrusionPreservesProfileAndRespectsWorldHeight)
{
    auto doc = std::make_unique<Document>();
    auto ids = doc->apply({AddPolyline{rectangle({0, 20}, {40, 0}), L"0"}, AddCircle{{{10, 10}, 3}, L"0"}, AddLine{{{}, {1, 0}}, L"0"}});
    EXPECT_THROW(doc->apply({ExtrudeProfile{ids[2], 2, L"0"}}), std::invalid_argument);
    auto bodies = doc->apply({ExtrudeProfile{ids[0], 8, L"0"}, ExtrudeProfile{ids[1], -5, L"0"}});
    auto model = doc->snapshot();
    EXPECT_EQ(model.entities.size(), 5u);
    auto a = std::get<SolidInfo>(model.entities.at(bodies[0]).geometry);
    auto b = std::get<SolidInfo>(model.entities.at(bodies[1]).geometry);
    ASSERT_TRUE(a.extents && b.extents);
    EXPECT_NEAR(a.extents->maximum.z, 8, 1e-6);
    EXPECT_NEAR(b.extents->minimum.z, -5, 1e-6);
    EXPECT_THROW(doc->apply({MoveEntity{ids[0], {0, 0, 1}}}), std::invalid_argument);
    doc->apply({SetLayerFlag{L"0", LayerFlag::Locked, true}});
    EXPECT_THROW(doc->apply({EraseEntity{bodies[0]}}), std::invalid_argument);
}

/// 验证首次创建标注的伴随图层也可回滚和撤销。
TEST(OcctDocument, FirstDimensionLeavesNoLayerOnRollbackOrUndo)
{
    auto d = std::make_unique<Document>();
    auto before = d->snapshot();
    // 在当前测试文档中添加固定尺寸的对齐标注。
    auto place = [&] { d->apply({AddDimension{{DimensionKind::Aligned, {0, 0}, {40, 0}, {0, 5}}, L"0"}}); };
    EXPECT_THROW(d->atomic(
                     // 添加标注后模拟事务异常，检查未提交的标注被撤销。
                     [&]
                     {
                         place();
                         throw std::logic_error("abort");
                     }),
                 std::logic_error);
    EXPECT_EQ(firstDifference(before, d->snapshot()), "");
    place();
    auto after = d->snapshot();
    ASSERT_TRUE(d->undo());
    EXPECT_EQ(firstDifference(before, d->snapshot()), "");
    ASSERT_TRUE(d->redo());
    EXPECT_EQ(firstDifference(after, d->snapshot()), "");
    d->undo();
    place();
    EXPECT_EQ(d->snapshot().entities.size(), 1u);
}

/// 验证原生标注与命名块在工程重开及历史操作中保留。
TEST(OcctDocument, AnnotationsAndNamedBlocksSurviveProjectAndHistory)
{
    QTemporaryDir dir;
    const auto file = dir.filePath("尺寸块.agcad").toStdWString();
    auto d = std::make_unique<Document>();
    const auto ids = d->apply({AddLine{{{10, 20}, {40, 60}}, L"0"}, AddText{{{10, 25}, L"零件 A", 3, 0}, L"0"},
                               AddDimension{{DimensionKind::Aligned, {10, 20}, {40, 60}, {50, 60}}, L"0"},
                               AddDimension{{DimensionKind::Linear, {10, 20}, {40, 60}, {20, 5}}, L"0"},
                               AddDimension{{DimensionKind::Radius, {60, 30}, {65, 30}, {}, 0, 4}, L"0"},
                               AddDimension{{DimensionKind::Diameter, {70, 50}, {75, 50}, {}, 0, 5}, L"0"}});
    const auto initial = d->snapshot();
    EXPECT_EQ(initial.entities.size(), 6u);
    EXPECT_EQ(std::get<Dimension>(initial.entities.at(ids[2]).geometry).measurement(), 50);
    EXPECT_EQ(std::get<Dimension>(initial.entities.at(ids[3]).geometry).measurement(), 30);
    EXPECT_EQ(std::get<Dimension>(initial.entities.at(ids[5]).geometry).measurement(), 10);
    EXPECT_THROW(d->apply({OffsetEntity{ids[1], 2}}), std::invalid_argument);
    EXPECT_THROW(d->apply({AddDimension{{DimensionKind::Aligned, {}, {}, {}}, L"0"}}), std::invalid_argument);
    d->apply({SetText{ids[1], L"样件 B", 4, 0.2}});
    d->apply({DefineBlock{L"组件", {10, 20}, {ids[0], ids[1]}}});
    const auto ref = d->apply({InsertBlock{L"组件", {120, 20}, 2, pi / 2, L"0"}}).front();
    d->apply({RenameBlock{L"组件", L"组件A"}});
    auto model = d->snapshot();
    EXPECT_EQ(model.blocks.at(L"组件A").references, 1);
    const auto &b = std::get<BlockInstance>(model.entities.at(ref).geometry);
    EXPECT_EQ(b.name, L"组件A");
    EXPECT_EQ(b.scale.y, 2);
    EXPECT_EQ(std::get<TextLabel>(model.entities.at(ids[1]).geometry).content, L"样件 B");
    EXPECT_THROW(d->apply({DeleteBlock{L"组件A"}}), std::invalid_argument);
    ASSERT_TRUE(d->undo());
    EXPECT_EQ(d->snapshot().blocks.count(L"组件"), 1u);
    ASSERT_TRUE(d->redo());
    EXPECT_EQ(firstDifference(model, d->snapshot()), "");
    d->saveCopy(file);
    d.reset();
    d = Document::open(file);
    EXPECT_EQ(firstDifference(model, d->snapshot()), "");
    d->apply({EraseEntity{ref}});
    d->apply({DeleteBlock{L"组件A"}});
    EXPECT_TRUE(d->snapshot().blocks.empty());
}

/// 验证工作副本可再次编辑和重开，外部原件字节保持一致。
TEST(OcctDocument, WritesReadsEditsAndReopensWithoutChangingOriginal)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const auto source = dir.filePath(QStringLiteral("原图 A.agcad"));
    const auto target = dir.filePath(QStringLiteral("已改层.agcad"));
    auto doc = std::make_unique<Document>();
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

    constexpr auto format = storage::FileFormat::Project;
    constexpr auto magic = storage::projectSignature;
    auto original = storage::DrawingSource::open(source, format);
    ASSERT_EQ(original.index(), 0u);
    auto fingerprint = std::get<0>(original)->fingerprint();
    EXPECT_EQ(fingerprint.signature, magic);
    std::get<0>(original).reset();
    doc = Document::open(source.toStdWString());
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
    doc = Document::open(target.toStdWString());
    EXPECT_EQ(firstDifference(modified, doc->snapshot()), "");
    auto after = storage::DrawingSource::open(source, format);
    ASSERT_EQ(after.index(), 0u);
    EXPECT_EQ(fingerprint.sha256, std::get<0>(after)->fingerprint().sha256);
}

/// 验证失败批次回滚部分写入，成功批次整体撤销和重做。
TEST(OcctDocument, RollsBackPartialFailureAndGroupsUndoRedo)
{
    auto doc = std::make_unique<Document>();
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

/// 验证后续批次失败时先前提交仍然存在。
TEST(OcctDocument, FailedBatchPreservesThePreviousCommit)
{
    auto doc = std::make_unique<Document>();
    const auto before = doc->snapshot();
    doc->apply(drawingBatch);
    const auto committed = doc->snapshot();
    // 在第二次写入时拒绝包含非法符号的层名，覆盖事务已开始之后的回滚路径。
    EXPECT_THROW(doc->apply({CreateLayer{L"待撤回"}, CreateLayer{L"无效:层*"}}), std::invalid_argument);
    EXPECT_EQ(firstDifference(committed, doc->snapshot()), "");
    ASSERT_TRUE(doc->undo());
    EXPECT_EQ(firstDifference(before, doc->snapshot()), "");
}

/// 验证工程隔离及文档所属线程限制。
TEST(OcctDocument, KeepsDocumentsIndependentAndRejectsWorkerAccess)
{
    auto first = std::make_unique<Document>();
    auto second = std::make_unique<Document>();
    first->apply(drawingBatch);
    EXPECT_TRUE(second->snapshot().entities.empty());
    // 从后台任务请求文档快照，用于检验跨线程访问约束。
    auto job = std::async(std::launch::async, [&] { return first->snapshot(); });
    EXPECT_THROW((void)job.get(), std::logic_error);
    EXPECT_EQ(first->snapshot().entities.size(), 2u);
}
} // namespace
} // namespace agentcad::occt
