#include "model.h"
#include <BRepCheck_Analyzer.hxx>
#include <BRepExtrema_DistShapeShape.hxx>
#include <BRepGProp.hxx>
#include <GProp_GProps.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <cmath>

namespace agentcad::occt
{
namespace
{
Point3d coordinates(const gp_Pnt &p)
{
    if (!std::isfinite(p.X()) || !std::isfinite(p.Y()) || !std::isfinite(p.Z()))
        throw std::runtime_error("内核返回了无效的测量点");
    return {p.X(), p.Y(), p.Z()};
}

/// 多个面可能共用一条边，直接数遍历次数会重复统计。
int uniqueCount(const TopoDS_Shape &shape, TopAbs_ShapeEnum kind)
{
    TopTools_IndexedMapOfShape items;
    TopExp::MapShapes(shape, kind, items);
    return items.Extent();
}
} // namespace

SolidInspection inspect(const TopoDS_Shape &shape)
{
    const bool valid = BRepCheck_Analyzer(shape).IsValid();
    GProp_GProps surface, body;
    BRepGProp::SurfaceProperties(shape, surface, 1e-10);
    BRepGProp::VolumeProperties(shape, body, 1e-10, true);
    if (!std::isfinite(surface.Mass()) || !std::isfinite(body.Mass()) || surface.Mass() <= 0 || body.Mass() <= 0)
        throw std::runtime_error("无法计算实体表面积或体积");
    return {valid, uniqueCount(shape, TopAbs_SOLID), uniqueCount(shape, TopAbs_FACE), uniqueCount(shape, TopAbs_EDGE),
            uniqueCount(shape, TopAbs_VERTEX), surface.Mass(), body.Mass(), coordinates(body.CentreOfMass())};
}

Clearance minimumClearance(const TopoDS_Shape &a, const TopoDS_Shape &b)
{
    // 布尔结果可能是由多个实体组成的复合体。逐个传入 SOLID 使内核能识别完全包含的情况。
    std::optional<Clearance> best;
    for (TopExp_Explorer first(a, TopAbs_SOLID); first.More(); first.Next())
        for (TopExp_Explorer second(b, TopAbs_SOLID); second.More(); second.Next())
        {
            BRepExtrema_DistShapeShape query(first.Current(), second.Current());
            if (!query.IsDone() || query.NbSolution() < 1 || !std::isfinite(query.Value()) || query.Value() < 0)
                throw std::runtime_error("无法计算实体间距，请检查零件几何");
            if (!best || query.Value() < best->distance)
                best = Clearance{query.Value(), coordinates(query.PointOnShape1(1)), coordinates(query.PointOnShape2(1))};
            if (best->distance == 0)
                return *best;
        }
    if (!best)
        throw std::invalid_argument("请选择两个封闭实体");
    return *best;
}
} // namespace agentcad::occt
