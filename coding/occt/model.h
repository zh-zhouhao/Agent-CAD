#pragma once
#include <Standard_Failure.hxx>
#include <TopoDS_Shape.hxx>
#include <pythonoda/oda/drawing.h>
#include <pythonoda/storage/publish_copy.h>
#include <thread>

namespace pythonoda::oda
{
namespace detail
{
struct RuntimeState
{
    const std::thread::id owner = std::this_thread::get_id();

    void check() const
    {
        if (owner != std::this_thread::get_id())
            throw std::logic_error("请在文档所属线程操作模型");
    }
};
} // namespace detail

namespace occt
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
} // namespace occt

struct Drawing::Impl
{
    std::shared_ptr<detail::RuntimeState> runtime;
    std::shared_ptr<occt::Model> model = std::make_shared<occt::Model>();
    std::vector<std::shared_ptr<occt::Model>> past, future;
    // 句柄不随撤销回退，防止旧 Python 代理指向另一条分支的新对象。
    Handle next = 2;
    bool grouping = false, dirty = false, rejected = false;
    std::unique_ptr<storage::DrawingSource> source;
    QString workingPath;
    storage::DrawingFingerprint baseline{};

    void check() const
    {
        runtime->check();
    }

    void idle() const
    {
        check();
        if (grouping)
            throw std::logic_error("请先完成当前命令");
    }
};
} // namespace pythonoda::oda
