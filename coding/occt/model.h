#pragma once
#include <QString>
#include <Standard_Failure.hxx>
#include <TopoDS_Shape.hxx>
#include <agentcad/occt/document.h>
#include <thread>

namespace agentcad::occt
{
// 原生形体与二维元数据一起进入历史版本。所有建模操作只生成新拓扑，旧版本与当前版本可安全共享未改动的 TShape。
struct Model
{
    ModelSnapshot data{4, L"0", {{L"0", {}}}};
    std::map<Handle, TopoDS_Shape> shapes;
    std::map<Handle, std::vector<EntityInfo>> definitions;
    std::map<std::wstring, Handle> layerIds{{L"0", 1}};

    const EntityInfo &get(Handle id, bool write = true) const;
    const TopoDS_Shape &solid(Handle id, bool write = true) const;
    void writable(const std::wstring &layer) const;
    std::vector<Handle> edit(const std::vector<Edit> &changes, Handle &next);
    std::vector<EntityInfo> curves(const Edit &change) const;
};

void validateName(const std::wstring &name);
void validate(const EntityInfo &e);
void checkPoint(Point3d p);
SolidInfo measure(const TopoDS_Shape &shape);
TopoDS_Shape primitive(const Primitive &shape);
TopoDS_Shape extrude(const EntityInfo &profile, double height);
TopoDS_Shape combine(const TopoDS_Shape &a, const TopoDS_Shape &b, BooleanKind kind);
bool overlap(const TopoDS_Shape &a, const TopoDS_Shape &b);
TopoDS_Shape scaleSolid(const TopoDS_Shape &s, const Bounds3d &bounds, Vector3d factors);
TopoDS_Shape rotate(const TopoDS_Shape &s, Point3d a, Point3d b, double degrees);
TopoDS_Shape transform(const TopoDS_Shape &s, Point3d base, double degrees, Vector3d delta);

template <class F> auto invoke(F &&body)
{
    try
    {
        return body();
    }
    catch (const Standard_Failure &failure)
    {
        const auto *why = failure.GetMessageString();
        throw std::runtime_error(std::string("OCCT 几何操作失败，") + (why ? why : "未知错误"));
    }
}

Model readProject(const QString &path, Handle &next);
void writeProject(const QString &path, const Model &model, Handle next);
Model readStep(const QString &path, Handle &next);
void writeStep(const QString &path, const Model &model);

// 发布后的场景不可变。多个视口可读取同一版本，文件句柄与历史只归文档所有。
struct Scene
{
    const std::thread::id owner = std::this_thread::get_id();
    std::shared_ptr<const Model> model = std::make_shared<Model>();

    void check() const
    {
        if (owner != std::this_thread::get_id())
            throw std::logic_error("请在文档所属线程操作模型");
    }
};
} // namespace agentcad::occt
