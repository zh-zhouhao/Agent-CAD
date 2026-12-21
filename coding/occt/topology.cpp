#include "topology.h"
#include <BRepAdaptor_Curve.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepBndLib.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepExtrema_DistShapeShape.hxx>
#include <BRepGProp.hxx>
#include <BRepLProp_SLProps.hxx>
#include <BRep_Tool.hxx>
#include <Bnd_Box.hxx>
#include <GCPnts_QuasiUniformDeflection.hxx>
#include <GProp_GProps.hxx>
#include <IntCurvesFace_ShapeIntersector.hxx>
#include <Precision.hxx>
#include <TopExp.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopoDS.hxx>
#include <cmath>
#include <gp_Lin.hxx>

namespace agentcad::occt
{
namespace
{
Point3d coordinates(const gp_Pnt &p)
{
    return {p.X(), p.Y(), p.Z()};
}

int indexOf(const TopoDS_Shape &owner, const TopoDS_Shape &part)
{
    TopTools_IndexedMapOfShape parts;
    TopExp::MapShapes(owner, part.ShapeType(), parts);
    return parts.FindIndex(part);
}

void describeFace(TopologyHit &hit, const TopoDS_Face &face, double u, double v)
{
    GProp_GProps props;
    BRepGProp::SurfaceProperties(face, props, 1e-10);
    hit.area = props.Mass();
    BRepAdaptor_Surface surface(face);
    if (surface.GetType() == GeomAbs_Cylinder)
        hit.radius = surface.Cylinder().Radius();
    else if (surface.GetType() == GeomAbs_Sphere)
        hit.radius = surface.Sphere().Radius();
    BRepLProp_SLProps local(surface, u, v, 1, Precision::Confusion());
    if (local.IsNormalDefined())
    {
        // 曲面的参数法向可能朝向材料内部，尤其是经差集生成的孔壁。
        auto n = local.Normal();
        if (face.Orientation() == TopAbs_REVERSED)
            n.Reverse();
        hit.normal = Vector3d{n.X(), n.Y(), n.Z()};
    }
}

void describeEdge(TopologyHit &hit, const TopoDS_Edge &edge)
{
    GProp_GProps props;
    BRepGProp::LinearProperties(edge, props);
    hit.length = props.Mass();
    BRepAdaptor_Curve curve(edge);
    if (curve.GetType() == GeomAbs_Circle)
        hit.radius = curve.Circle().Radius();
    // 离散点只用于画布高亮，长度、半径和命中点直接来自原始拓扑。
    GCPnts_QuasiUniformDeflection samples(curve, std::max(Precision::Confusion(), *hit.length * 1e-4), GeomAbs_C0);
    if (samples.IsDone())
        for (int i = 1; i <= samples.NbPoints(); ++i)
            hit.edgePreview.push_back(coordinates(samples.Value(i)));
}
} // namespace

std::optional<TopologyHit> queryTopology(const TopoDS_Shape &shape, Handle owner, PickKind kind, const PickRay &ray)
{
    const gp_Dir eye(ray.eye.x, ray.eye.y, ray.eye.z);
    const gp_Pnt origin(ray.surface.x, ray.surface.y, ray.surface.z);
    IntCurvesFace_ShapeIntersector query;
    query.Load(shape, Precision::Confusion());
    query.Perform(gp_Lin(origin, eye), -RealLast(), RealLast());
    if (!query.IsDone() || !query.NbPnt())
        return {};
    // 视线方向朝向相机，取参数最大的交点，避免俯视时选到底面。
    int front = 1;
    for (int i = 2; i <= query.NbPnt(); ++i)
        if (query.WParameter(i) > query.WParameter(front))
            front = i;
    const auto face = query.Face(front);
    const auto surfacePoint = query.Pnt(front);
    TopologyHit hit{owner, kind, 0, coordinates(surfacePoint)};
    if (kind == PickKind::Face)
    {
        hit.index = indexOf(shape, face);
        describeFace(hit, face, query.UParameter(front), query.VParameter(front));
        return hit;
    }

    // 只在可见面的边界上查询。正交投影下到鼠标视线的距离就是平面拾取距离，
    // 直接使用三维命中点到边的距离会让倾斜面的拾取范围随视角缩小。
    const gp_Pnt cursor(ray.cursor.x, ray.cursor.y, ray.cursor.z);
    const gp_Lin line(cursor, eye);
    TopTools_IndexedMapOfShape boundary;
    TopExp::MapShapes(face, kind == PickKind::Edge ? TopAbs_EDGE : TopAbs_VERTEX, boundary);
    TopoDS_Edge segment;
    if (kind == PickKind::Edge)
    {
        Bnd_Box box;
        BRepBndLib::Add(face, box);
        const double span = std::sqrt(box.SquareExtent()) + 1;
        const auto center = cursor.Translated(gp_Vec(eye) * query.WParameter(front));
        segment = BRepBuilderAPI_MakeEdge(center.Translated(gp_Vec(eye) * -span), center.Translated(gp_Vec(eye) * span));
    }
    double best = ray.tolerance + Precision::Confusion();
    TopoDS_Shape nearest;
    auto consider = [&](const TopoDS_Shape &part, const gp_Pnt &point)
    {
        const double distance = line.Distance(point);
        if (distance >= best)
            return;
        // 一个曲面可能同时包围可见边和背面边。候选点向相机方向还有材料时拒绝穿透拾取。
        query.Perform(gp_Lin(point, eye), Precision::Confusion(), RealLast());
        if (!query.IsDone())
            return;
        for (int i = 1; i <= query.NbPnt(); ++i)
            if (query.WParameter(i) > Precision::Confusion())
                return;
        best = distance;
        nearest = part;
        hit.point = coordinates(point);
    };
    for (int i = 1; i <= boundary.Extent(); ++i)
    {
        const auto &part = boundary(i);
        if (kind == PickKind::Vertex)
        {
            consider(part, BRep_Tool::Pnt(TopoDS::Vertex(part)));
            continue;
        }
        const auto &edge = TopoDS::Edge(part);
        if (BRep_Tool::Degenerated(edge) || BRep_Tool::IsClosed(edge, face))
            continue;
        BRepExtrema_DistShapeShape distance(segment, edge);
        if (distance.IsDone() && distance.Value() < best)
            for (int k = 1; k <= distance.NbSolution(); ++k)
                consider(part, distance.PointOnShape2(k));
    }
    if (nearest.IsNull())
        return {};
    hit.index = indexOf(shape, nearest);
    if (kind == PickKind::Edge)
        describeEdge(hit, TopoDS::Edge(nearest));
    return hit;
}
} // namespace agentcad::occt
