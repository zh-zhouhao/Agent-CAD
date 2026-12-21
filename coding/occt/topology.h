#pragma once
#include <TopoDS_Shape.hxx>
#include <agentcad/occt/viewport.h>

namespace agentcad::occt
{
// 两条平行视线分别穿过着色像素和原始鼠标位置，容差已由视口换算为世界单位。
struct PickRay
{
    Point3d surface, cursor;
    Vector3d eye;
    double tolerance;
};

std::optional<TopologyHit> queryTopology(const TopoDS_Shape &shape, Handle owner, PickKind kind, const PickRay &ray);
} // namespace agentcad::occt
