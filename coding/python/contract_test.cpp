#include "bridge.h"
#include <QFileInfo>
#include <QLibrary>
#include <gtest/gtest.h>

namespace agentcad::scripts
{
// 此处只验证真实 CPython、pybind11 和宿主之间的命令契约。实体运算与工程回读由 OCCT 集成测试验收。
/// 验证 Python 模块、空间绘图操作和控制台的宿主契约。
TEST(PythonContract, SpatialScriptAndConsole)
{
    QLibrary library(CAD_BINDING_PATH);
    library.setLoadHints(QLibrary::PreventUnloadHint);
    const auto create = reinterpret_cast<CreateEngine>(library.resolve("createCadPythonV10"));
    ASSERT_TRUE(create) << library.errorString().toStdString();
    // 通过引擎接口释放测试创建的 Python 引擎。
    // 参数 engine 为待释放的脚本引擎。
    auto close = [](Engine *engine) { engine->release(); };
    auto root = QFileInfo(CAD_BINDING_PATH).absolutePath().toStdWString() + L"/python";
    std::unique_ptr<Engine, decltype(close)> engine(create(root), close);
    ModelSnapshot snapshot;
    snapshot.layers.emplace(L"0", LayerInfo{});
    Context host{};
    std::string view;
    // 在测试宿主中记录脚本请求的视图名。
    // 参数 name 为脚本传入的标准视图名。
    host.view = [&](const std::string &name) { view = name; };
    // 为 Python 查询提供测试维护的模型快照。
    host.model = [&]() -> const ModelSnapshot & { return snapshot; };
    std::vector<Edit> log;
    std::vector<Handle> checked;
    // 记录脚本传入的干涉检测对象，并返回固定的命中结果。
    // 参数 first 为第一个测试实体句柄，second 为第二个测试实体句柄。
    host.interferes = [&](Handle first, Handle second)
    {
        checked = {first, second};
        return true;
    };
    // 记录脚本交给宿主的编辑，并模拟相应的模型变化。
    // 参数 batch 为从 Python 绑定发出的编辑批次。
    host.edit = [&](const std::vector<Edit> &batch)
    {
        std::vector<Handle> results;
        for (const auto &edit : batch)
        {
            log.push_back(edit);
            Handle id = log.size();
            if (auto *layer = std::get_if<CreateLayer>(&edit))
                snapshot.layers[layer->name] = {};
            else if (auto *combine = std::get_if<CombineSolids>(&edit))
            {
                id = combine->target;
                snapshot.entities.erase(combine->tool);
            }
            else if (auto *erase = std::get_if<EraseEntity>(&edit))
                snapshot.entities.erase(erase->handle);
            else if (auto *poly = std::get_if<AddPolyline>(&edit))
                snapshot.entities[id].geometry = poly->path;
            else if (auto *solid = std::get_if<AddSolid>(&edit))
                snapshot.entities[id].geometry = SolidInfo{bounds(solid->shape), {}};
            else
                snapshot.entities[id].geometry = SolidInfo{};
            results.push_back(id);
        }
        return results;
    };

    const auto result = engine->run("script", CAD_SCRIPT_ROOT L"/examples/mounting_plate_3d.py", &host);
    ASSERT_TRUE(result.ok) << result.output;
    ASSERT_EQ(log.size(), 12u);
    EXPECT_EQ(view, "VISO");
    EXPECT_EQ(std::get<ExtrudeProfile>(log[2]).profile, 2u);
    EXPECT_EQ(std::get<EraseEntity>(log[3]).handle, 2u);
    for (size_t i = 4; i < log.size(); i += 2)
    {
        const auto &cylinder = std::get<Cylinder>(std::get<AddSolid>(log[i]).shape);
        EXPECT_EQ(cylinder.base.z, -1);
        EXPECT_EQ(cylinder.base.x, i < 8 ? 12 : 108);
        EXPECT_EQ(cylinder.base.y, i % 4 == 0 ? 12 : 68);
        EXPECT_EQ(cylinder.height, 12);
        const auto &combine = std::get<CombineSolids>(log[i + 1]);
        EXPECT_EQ(combine.target, 3u);
        EXPECT_EQ(combine.tool, i + 1);
        EXPECT_EQ(combine.kind, BooleanKind::Subtract);
    }
    EXPECT_EQ(snapshot.entities.size(), 1u);
    // 用测试宿主上下文执行 Python 代码块。
    // 参数 code 为待执行的 Python 源码。
    auto run = [&](const std::wstring &code) { return engine->run("console:block:contract", code, &host); };
    const auto console = run(LR"PY(
sdk_names = {item["name"] for item in cad.operations.catalog()}
assert "sdk.draw.sphere" in sdk_names and "sdk.draw.circle" in sdk_names
ai_catalog = {item["name"]: item for item in cad.operations.catalog(ai_only=True)}
assert ai_catalog["plan_draw_sphere"]["source"] == "sdk.draw.sphere"
b = cad.draw.box((1,2,3), 4,5,6)
assert b.type == "3DSOLID" and b.bounds3d == ((1,2,3),(5,7,9)) and b.volume is None
s = cad.ops.execute("SPHERE", center=(2,3,4), radius=3).entity
assert b.interferes(s) is True
assert cad.ops.execute("UNION", target=b, tool=s).entity.id == b.id
cad.ops.execute("VRIGHT")
)PY");
    ASSERT_TRUE(console.ok) << console.output;
    EXPECT_EQ(view, "VRIGHT");
    EXPECT_EQ(checked, (std::vector<Handle>{13, 14}));
    EXPECT_FALSE(run(L"s.id").ok);
    EXPECT_FALSE(run(L"b.interferes(b)").ok);
    EXPECT_FALSE(run(L"b.interferes(s)").ok);
    EXPECT_FALSE(run(L"b.interferes(None)").ok);
    EXPECT_FALSE(run(L"cad.draw.sphere((0,0,float('nan')), 1)").ok);
    EXPECT_FALSE(run(L"cad.ops.execute('SUBTRACT', target=b)").ok);
    EXPECT_EQ(log.size(), 15u);

    const auto replay = run(LR"PY(
from cad import _recording
steps = [
    dict(op="box", points=[[1, 2], [41, 32]], z=3, sizes=[40, 30, 8], layer="0", out=1),
    dict(op="cylinder", points=[[8, 9]], z=-1, sizes=[3, 15], layer="0", out=2),
    dict(op="combine", kind="SUBTRACT", target=1, tool=2),
    dict(op="move", ref=1, delta=[0, 0], dz=20, type="3DSOLID"),
]
template = _recording.build(dict(steps=steps))
assert len(template["parameters"]) == 4
scope = {"__name__": "template"}
exec(template["source"], scope)
scope["draw_recording"](insert_x=20, insert_y=30, length=80)
)PY");
    ASSERT_TRUE(replay.ok) << replay.output;
    ASSERT_EQ(log.size(), 19u);
    const auto &box = std::get<Box>(std::get<AddSolid>(log[15]).shape);
    EXPECT_EQ(box.corner.x, 20);
    EXPECT_EQ(box.corner.z, 3);
    EXPECT_EQ(box.length, 80);
    EXPECT_EQ(box.height, 8);
    const auto &drill = std::get<Cylinder>(std::get<AddSolid>(log[16]).shape);
    EXPECT_EQ(drill.base.x, 34);
    EXPECT_EQ(drill.base.y, 37);
    EXPECT_EQ(drill.radius, 3);
    EXPECT_EQ(std::get<CombineSolids>(log[17]).target, 16u);
    EXPECT_EQ(std::get<CombineSolids>(log[17]).tool, 17u);
    EXPECT_EQ(std::get<MoveEntity>(log[18]).delta.z, 20);
    EXPECT_FALSE(run(L"_recording.build(dict(steps=steps[1:]))").ok);
    EXPECT_EQ(log.size(), 19u);
    ASSERT_TRUE(run(L"cad.ops.execute('ROTATE3D', target=b, first=(0,0,1), second=(0,2,1), angle=-45)").ok);
    ASSERT_EQ(log.size(), 20u);
    EXPECT_EQ(std::get<RotateSolid>(log.back()).degrees, -45);
    ASSERT_TRUE(run(L"cad.ops.execute('SCALE3D', target=b, factors=(2,1,0.5))").ok);
    EXPECT_EQ(std::get<ScaleSolid>(log.back()).factors.z, .5);
    ASSERT_TRUE(run(L"cad.ops.execute('SCALE3D', target=b, factors=3)").ok);
    EXPECT_EQ(std::get<ScaleSolid>(log.back()).factors.y, 3);
    EXPECT_FALSE(run(L"cad.ops.execute('SCALE3D', target=b, factors=(0,2,3))").ok);
    EXPECT_FALSE(run(L"cad.ops.execute('SCALE3D', target=b, factors=(1,2))").ok);
    EXPECT_EQ(log.size(), 22u);
}
} // namespace agentcad::scripts
