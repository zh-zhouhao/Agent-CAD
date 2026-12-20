#include "curve_operations.h"
#include <DbArc.h>
#include <DbCircle.h>
#include <DbLine.h>
#include <DbPolyline.h>
#include <algorithm>
#include <cmath>
#include <limits>

namespace pythonoda::oda::detail
{
namespace
{
void require(OdResult result, const char *operation)
{
    if (result != eOk)
        throw std::invalid_argument(std::string(operation) + " 失败 (ODA " + std::to_string(int(result)) + ")");
}

OdGePoint3d asPoint(Point3d p)
{
    if (!std::isfinite(p.x) || !std::isfinite(p.y) || p.z != 0)
        throw std::invalid_argument("请输入有限的二维点");
    return {p.x, p.y, 0};
}

OdGePoint3d closest(OdDbCurve *curve, const OdGePoint3d &point)
{
    // 本机 SDK 的 OdCurveFunctions 仅为直线与圆弧实现最近点协议。
    if (auto circle = OdDbCircle::cast(curve); !circle.isNull())
    {
        const auto radial = point - circle->center();
        if (radial.length() <= distanceTolerance)
            throw std::invalid_argument("请在圆周附近指定拾取点");
        return circle->center() + radial.normal() * circle->radius();
    }
    if (auto path = OdDbPolyline::cast(curve); !path.isNull())
    {
        OdGePoint3d best;
        double distance = std::numeric_limits<double>::infinity();
        for (unsigned i = 1; i < path->numVerts() + unsigned(path->isClosed()); ++i)
        {
            OdGePoint3d a, b;
            path->getPointAt(i - 1, a);
            path->getPointAt(i % path->numVerts(), b);
            const auto ab = b - a;
            if (ab.length() <= distanceTolerance)
                continue;
            const auto foot = a + ab * std::clamp((point - a).dotProduct(ab) / ab.dotProduct(ab), 0.0, 1.0);
            if (foot.distanceTo(point) < distance)
            {
                best = foot;
                distance = best.distanceTo(point);
            }
        }
        if (!std::isfinite(distance))
            throw std::invalid_argument("找不到有效多段线段");
        return best;
    }
    OdGePoint3d result;
    require(curve->getClosestPointTo(point, result), "getClosestPointTo");
    return result;
}

OdDbCurvePtr part(const OdRxObjectPtr &item, OdDbCurve *source)
{
    auto curve = OdDbCurve::cast(item);
    if (curve.isNull() || !curve->objectId().isNull())
        throw std::runtime_error("ODA 未返回独立曲线");
    // ODA 偏移可能返回负 Z 的对象坐标系。只转换新生成的直段，按世界坐标重建，避免镜像源图形。
    if (auto path = OdDbPolyline::cast(curve); !path.isNull() && path->normal().isEqualTo(-OdGeVector3d::kZAxis) && !path->hasBulges() &&
                                               !path->hasWidth() && path->elevation() == 0 && path->thickness() == 0)
    {
        auto flat = OdDbPolyline::createObject();
        flat->setNormal(OdGeVector3d::kZAxis);
        for (unsigned i = 0; i < path->numVerts(); ++i)
        {
            OdGePoint3d p;
            path->getPointAt(i, p);
            if (p.z != 0)
                throw std::invalid_argument("偏移结果超出 XY 平面");
            flat->addVertexAt(i, OdGePoint2d(p.x, p.y));
        }
        flat->setClosed(path->isClosed());
        curve = flat;
    }
    curve->setPropertiesFrom(source);
    return curve;
}
} // namespace

Curves offset(OdDbCurve *source, const OffsetEntity &op)
{
    auto d = op.distance;
    if (!std::isfinite(d) || std::abs(d) <= distanceTolerance || (op.side && d < 0))
        throw std::invalid_argument("偏移距离不能为零，指定侧点时请输入正距离");
    // 径向偏移直接调整副本半径，避免 SDK 改变圆弧法向或端点顺序。
    auto radial = [&](auto circle)
    {
        if (op.side)
        {
            const auto diff = asPoint(*op.side).distanceTo(circle->center()) - circle->radius();
            if (std::abs(diff) <= distanceTolerance)
                throw std::invalid_argument("请指定圆内或圆外一点");
            d = std::copysign(d, diff);
        }
        const auto radius = circle->radius() + d;
        if (!std::isfinite(radius) || radius <= distanceTolerance)
            throw std::invalid_argument("偏移后的半径必须大于零");
        auto copy = decltype(circle)(circle->clone());
        copy->setRadius(radius);
        return Curves{OdDbCurve::cast(copy)};
    };
    if (auto circle = OdDbCircle::cast(source); !circle.isNull())
        return radial(circle);
    if (auto arc = OdDbArc::cast(source); !arc.isNull())
        return radial(arc);
    // 对有向线段，右侧为正。
    if (op.side)
    {
        const auto pos = asPoint(*op.side);
        const auto foot = closest(source, pos);
        OdGeVector3d tangent;
        require(source->getFirstDeriv(foot, tangent), "getFirstDeriv");
        const auto side = tangent.crossProduct(pos - foot).z;
        if (std::abs(side) <= distanceTolerance * tangent.length())
            throw std::invalid_argument("请在曲线一侧指定偏移方向");
        if (side > 0)
            d = -d;
    }
    OdRxObjectPtrArray parts;
    // 直线与直段多段线的 SDK 正向为左，统一转换为命令的右侧正向。
    require(source->getOffsetCurves(-d, parts), "getOffsetCurves");
    if (parts.empty())
        throw std::invalid_argument("该距离无法生成有效偏移曲线");
    Curves result;
    for (unsigned i = 0; i < parts.size(); ++i)
        result.push_back(part(parts[i], source));
    return result;
}

Curves trim(OdDbCurve *source, const Curves &cutters, Point3d pick)
{
    const auto onCurve = closest(source, asPoint(pick));
    double at = 0, first = 0, last = 0;
    require(source->getParamAtPoint(onCurve, at), "getParamAtPoint");
    require(source->getStartParam(first), "getStartParam");
    require(source->getEndParam(last), "getEndParam");
    const bool closed = source->isClosed();
    const double eps = 1e-10 * std::max(1.0, std::abs(last - first));
    std::vector<double> cuts;
    for (const auto &cutter : cutters)
    {
        OdGePoint3dArray points;
        require(source->intersectWith(cutter, OdDb::kOnBothOperands, points), "intersectWith");
        for (unsigned i = 0; i < points.size(); ++i)
        {
            if (points[i].distanceTo(onCurve) <= distanceTolerance)
                throw std::invalid_argument("请点选要移除的区段，避开交点");
            double value = 0;
            require(source->getParamAtPoint(points[i], value), "getParamAtPoint");
            if (!closed && (value <= first + eps || value >= last - eps))
                continue;
            if (closed && value >= last - eps)
                value = first;
            cuts.push_back(value);
        }
    }
    std::sort(cuts.begin(), cuts.end());
    cuts.erase(std::unique(cuts.begin(), cuts.end(), [eps](double a, double b) { return std::abs(a - b) <= eps; }), cuts.end());
    if (cuts.size() < (closed ? 2u : 1u))
        throw std::invalid_argument("没有足够的有效交点，闭合曲线至少需要两个交点");
    // 只按拾取点两侧相邻的边界切分。闭合曲线的首尾参数是同一个位置。
    const auto after = std::upper_bound(cuts.begin(), cuts.end(), at);
    OdGeDoubleArray params;
    if (after != cuts.begin())
        params.append(*std::prev(after));
    else if (closed)
        params.append(cuts.back());
    if (after != cuts.end())
        params.append(*after);
    else if (closed)
        params.append(cuts.front());
    if (params.size() == 2 && params[0] > params[1])
        std::swap(params[0], params[1]);
    OdRxObjectPtrArray parts;
    require(source->getSplitCurves(params, parts), "getSplitCurves");
    Curves result;
    unsigned removed = 0;
    for (unsigned i = 0; i < parts.size(); ++i)
    {
        auto curve = part(parts[i], source);
        if (closest(curve, onCurve).distanceTo(onCurve) <= distanceTolerance)
            ++removed;
        else
            result.push_back(curve);
    }
    if (removed != 1 || result.empty())
        throw std::invalid_argument("无法唯一确定修剪段，请重新选点");
    return result;
}
} // namespace pythonoda::oda::detail
