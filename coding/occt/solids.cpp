#include "model.h"
#include <BRepAlgoAPI_Common.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepBndLib.hxx>
#include <BRepBuilderAPI_GTransform.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakePolygon.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <BRepGProp.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepPrimAPI_MakePrism.hxx>
#include <BRepPrimAPI_MakeSphere.hxx>
#include <Bnd_Box.hxx>
#include <GProp_GProps.hxx>
#include <NCollection_List.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Wire.hxx>
#include <cmath>
#include <gp_Circ.hxx>
#include <gp_GTrsf.hxx>

namespace agentcad::occt
{
namespace
{
/// 把通用模型点转换为 OCCT 空间点。
/// @param p 通用模型坐标。
gp_Pnt point(Point3d p)
{
    return {p.x, p.y, p.z};
}

/// 用 OCCT 对实体形体进行体积积分。
/// @param shape 待测实体拓扑。
double volume(const TopoDS_Shape &shape)
{
    if (shape.IsNull() || !TopExp_Explorer(shape, TopAbs_SOLID).More())
        return 0;
    GProp_GProps props;
    // 非等比缩放会把部分解析曲面变成样条。固定阶积分会漏算椭圆孔体积，因此使用自适应积分。
    BRepGProp::VolumeProperties(shape, props, 1e-10, true);
    return props.Mass();
}

/// 运行由模板类型指定的布尔算法并校验产物。
/// @tparam Algorithm 要使用的 OCCT 布尔算法类。
/// @param a 第一操作数拓扑。
/// @param b 第二操作数拓扑。
template <class Algorithm> TopoDS_Shape booleanResult(const TopoDS_Shape &a, const TopoDS_Shape &b)
{
    Algorithm op;
    NCollection_List<TopoDS_Shape> subjects, tools;
    subjects.Append(a);
    tools.Append(b);
    op.SetArguments(subjects);
    op.SetTools(tools);
    // 默认布尔算法可能增加输入面的容差或拆边，绝不能污染只读干涉检查和撤销版本。
    op.SetNonDestructive(true);
    op.Build();
    if (!op.IsDone() || op.HasErrors())
        throw std::runtime_error("布尔运算失败，请检查相切面及模型公差");
    return op.Shape();
}
} // namespace

/// 测量原生形体的三维范围和体积，生成快照数据。
/// @param shape 待测 OCCT 形体。
SolidInfo measure(const TopoDS_Shape &shape)
{
    if (shape.IsNull() || !BRepCheck_Analyzer(shape).IsValid())
        throw std::invalid_argument("无效的实体拓扑");
    const auto mass = volume(shape);
    if (!std::isfinite(mass) || mass <= 0)
        throw std::invalid_argument("结果没有有效的封闭体积");
    Bnd_Box box;
    BRepBndLib::AddOptimal(shape, box, false, false);
    if (box.IsVoid() || box.IsOpen())
        throw std::invalid_argument("无法测量实体范围");
    Bounds3d limits;
    auto &lo = limits.minimum;
    auto &hi = limits.maximum;
    box.Get(lo.x, lo.y, lo.z, hi.x, hi.y, hi.z);
    bounds(Box{lo, hi.x - lo.x, hi.y - lo.y, hi.z - lo.z});
    return {limits, mass};
}

/// 从基本实体描述创建原生 B-Rep。
/// @param shape 长方体、圆柱体或球体的参数。
TopoDS_Shape primitive(const Primitive &shape)
{
    bounds(shape);
    if (auto b = std::get_if<Box>(&shape))
        return BRepPrimAPI_MakeBox(point(b->corner), b->length, b->width, b->height).Shape();
    if (auto c = std::get_if<Cylinder>(&shape))
        return BRepPrimAPI_MakeCylinder(gp_Ax2(point(c->base), gp::DZ()), c->radius, c->height).Shape();
    const auto &s = std::get<Sphere>(shape);
    return BRepPrimAPI_MakeSphere(point(s.center), s.radius).Shape();
}

/// 由平面封闭轮廓生成沿 Z 方向的实体。
/// @param profile 待拉伸的轮廓实体。
/// @param height 有符号拉伸高度。
TopoDS_Shape extrude(const EntityInfo &profile, double height)
{
    validateExtrusion(height);
    TopoDS_Wire wire;
    if (auto c = std::get_if<Circle>(&profile.geometry))
    {
        const gp_Circ circle(gp_Ax2(point(c->center), gp::DZ()), c->radius);
        wire = BRepBuilderAPI_MakeWire(BRepBuilderAPI_MakeEdge(circle).Edge()).Wire();
    }
    else if (auto path = std::get_if<Polyline>(&profile.geometry); path && path->closed)
    {
        BRepBuilderAPI_MakePolygon polygon;
        for (auto p : path->points)
            polygon.Add(point(p));
        polygon.Close();
        if (!polygon.IsDone())
            throw std::invalid_argument("无法闭合轮廓");
        wire = polygon.Wire();
    }
    else
        throw std::invalid_argument("请选择圆或闭合多段线");
    BRepBuilderAPI_MakeFace face(wire, true);
    if (!face.IsDone() || !BRepCheck_Analyzer(face.Face()).IsValid())
        throw std::invalid_argument("拉伸轮廓必须包围有效区域且不能自交");
    return BRepPrimAPI_MakePrism(face.Face(), gp_Vec(0, 0, height)).Shape();
}

/// 用布尔公共部分判断两个形体是否存在体积干涉。
/// @param a 第一形体。
/// @param b 第二形体。
bool overlap(const TopoDS_Shape &a, const TopoDS_Shape &b)
{
    return volume(booleanResult<BRepAlgoAPI_Common>(a, b)) > 0;
}

/// 按指定模式计算两个实体的布尔结果。
/// @param a 主实体。
/// @param b 另一实体，差集时为切除工具。
/// @param kind 并集、差集或交集模式。
TopoDS_Shape combine(const TopoDS_Shape &a, const TopoDS_Shape &b, BooleanKind kind)
{
    switch (kind)
    {
    case BooleanKind::Unite:
        return booleanResult<BRepAlgoAPI_Fuse>(a, b);
    case BooleanKind::Subtract:
        if (!overlap(a, b))
            throw std::invalid_argument("两个实体没有重叠体积");
        return booleanResult<BRepAlgoAPI_Cut>(a, b);
    case BooleanKind::Intersect:
        return booleanResult<BRepAlgoAPI_Common>(a, b);
    default:
        throw std::invalid_argument("未知布尔运算");
    }
}

/// 以包围盒中心为基点沿世界轴缩放实体。
/// @param s 原实体拓扑。
/// @param box 原实体包围盒。
/// @param k 三个世界轴的缩放倍率。
TopoDS_Shape scaleSolid(const TopoDS_Shape &s, const Bounds3d &box, Vector3d k)
{
    validateScale(k);
    const auto center = box.center();
    const auto size = box.size();
    // 在进入 OCCT 前排除低于建模精度或超出数值范围的目标尺寸。
    bounds(Box{center, size.x * k.x, size.y * k.y, size.z * k.z});
    if (k.x == k.y && k.x == k.z)
    {
        gp_Trsf scale;
        scale.SetScale(point(center), k.x);
        return BRepBuilderAPI_Transform(s, scale, true).Shape();
    }
    // 世界坐标变换 p' = C + K(p-C)。非等比变换可能更改曲面类型，始终复制，保留原有撤销版本。
    const gp_Mat matrix(k.x, 0, 0, 0, k.y, 0, 0, 0, k.z);
    const gp_XYZ translation(center.x * (1 - k.x), center.y * (1 - k.y), center.z * (1 - k.z));
    validateDisplacement({translation.X(), translation.Y(), translation.Z()});
    BRepBuilderAPI_GTransform result(s, gp_GTrsf(matrix, translation), true);
    if (!result.IsDone())
        throw std::runtime_error("三维缩放失败，请检查尺寸与模型公差");
    return result.Shape();
}

/// 绕两点定义的空间轴旋转实体。
/// @param s 原实体拓扑。
/// @param a 轴起点。
/// @param b 轴终点。
/// @param degrees 角度，单位为度。
TopoDS_Shape rotate(const TopoDS_Shape &s, Point3d a, Point3d b, double degrees)
{
    const auto u = rotationAxis(a, b, degrees);
    gp_Trsf rotation;
    rotation.SetRotation(gp_Ax1(point(a), gp_Dir(u.x, u.y, u.z)), std::remainder(degrees, 360.0) * (pi / 180));
    return BRepBuilderAPI_Transform(s, rotation, false).Shape();
}

/// 围绕过基点的 Z 轴旋转，再按空间向量平移实体。
/// @param s 原实体拓扑。
/// @param base 旋转基点。
/// @param degrees 角度，单位为度。
/// @param delta 随后应用的位移。
TopoDS_Shape transform(const TopoDS_Shape &s, Point3d base, double degrees, Vector3d delta)
{
    gp_Trsf tr;
    if (degrees != 0)
        tr.SetRotation(gp_Ax1(point(base), gp::DZ()), std::remainder(degrees, 360.0) * (pi / 180));
    gp_Trsf move;
    move.SetTranslation(gp_Vec(delta.x, delta.y, delta.z));
    return BRepBuilderAPI_Transform(s, move * tr, false).Shape();
}
} // namespace agentcad::occt
