#include <agentcad/core/geometry.h>

#include <cmath>
#include <stdexcept>

namespace agentcad
{
namespace
{
/// 检查二维编辑坐标是否有限且严格位于 XY 平面。
/// @param p 待校验的点。
void checkPoint(Point3d p)
{
    if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z))
        throw std::invalid_argument("Coordinates must be finite");
    if (p.z != 0)
        throw std::invalid_argument("Editing requires zero elevation");
}

/// 验证二维编辑要求的正 Z 单位法向。
/// @param normal 原几何的法向量。
void checkNormal(Vector3d normal)
{
    if (normal.x != 0 || normal.y != 0 || normal.z != 1)
        throw std::invalid_argument("Editing requires a positive unit Z normal");
}
} // namespace

/// 校验直线的二维坐标、法向和最小长度。
/// @param line 待编辑直线。
void validatePlanar(const Line &line)
{
    checkPoint(line.start);
    checkPoint(line.end);
    checkNormal(line.normal);
    const auto length = std::hypot(line.end.x - line.start.x, line.end.y - line.start.y);
    if (!std::isfinite(length) || length <= distanceTolerance)
        throw std::invalid_argument("Line length must be finite and greater than tolerance");
}

/// 校验圆的二维圆心、法向和最小半径。
/// @param circle 待编辑圆。
void validatePlanar(const Circle &circle)
{
    checkPoint(circle.center);
    checkNormal(circle.normal);
    if (!std::isfinite(circle.radius) || circle.radius <= distanceTolerance)
        throw std::invalid_argument("Circle radius must be finite and greater than tolerance");
}

/// 把角度归一到零至一周的半开区间。
/// @param radians 原角度，单位为弧度。
double positiveAngle(double radians)
{
    const double angle = std::fmod(radians, 2 * pi);
    return angle < 0 ? angle + 2 * pi : angle;
}

/// 按相对扫角比例计算圆弧上的点。
/// @param arc 圆弧几何。
/// @param fraction 从起点起算的扫角比例。
Point3d arcPoint(const Arc &arc, double fraction)
{
    const double a = arc.start + fraction * arc.sweep;
    return {arc.center.x + arc.radius * std::cos(a), arc.center.y + arc.radius * std::sin(a), arc.center.z};
}

/// 校验圆弧的平面、起始角、扫角和弧长。
/// @param arc 待编辑圆弧。
void validatePlanar(const Arc &arc)
{
    validatePlanar(Circle{arc.center, arc.radius, arc.normal});
    if (!std::isfinite(arc.start) || !(arc.sweep > 0 && arc.sweep < 2 * pi) || arc.radius * arc.sweep <= distanceTolerance)
        throw std::invalid_argument("圆弧角度无效");
}

/// 构造穿过中间点的三点弧，并统一为逆时针存储。
/// @param a 起点。
/// @param b 经过点。
/// @param c 终点。
Arc threePointArc(Point3d a, Point3d b, Point3d c)
{
    validatePlanar(Line{a, b});
    validatePlanar(Line{a, c});
    validatePlanar(Line{b, c});
    // 以首点为局部原点，避免大地坐标直接平方相减时丢失小尺寸。
    const double x = b.x - a.x, y = b.y - a.y, u = c.x - a.x, v = c.y - a.y;
    const double cross = x * v - y * u;
    if (std::abs(cross) <= distanceTolerance * std::hypot(u, v))
        throw std::invalid_argument("圆弧的三个点不能共线");
    const double m = x * x + y * y, n = u * u + v * v;
    Point3d center{a.x + (m * v - n * y) / (2 * cross), a.y + (n * x - m * u) / (2 * cross)};
    // 交换顺时针输入的两个端点，按逆时针存储，同时保留经过 b 的那段弧。
    if (cross < 0)
        std::swap(a, c);
    // 计算从圆心指向指定点的极角。
    // 参数 p 为圆周上的模型点。
    auto angle = [&](Point3d p) { return std::atan2(p.y - center.y, p.x - center.x); };
    Arc result{center, std::hypot(center.x - a.x, center.y - a.y), positiveAngle(angle(a)), positiveAngle(angle(c) - angle(a))};
    validatePlanar(result);
    return result;
}

/// 校验由直线段组成的二维多段线。
/// @param path 含顶点和闭合标志的多段线。
void validatePlanar(const Polyline &path)
{
    checkNormal(path.normal);
    if (!path.bulges.empty() || !path.widths.empty())
        throw std::invalid_argument("仅支持无宽度的直线段多段线");
    if (path.points.size() < (path.closed ? 3u : 2u))
        throw std::invalid_argument("多段线至少两点，闭合至少三点");
    for (std::size_t i = 1; i < path.points.size(); ++i)
        validatePlanar(Line{path.points[i - 1], path.points[i]});
    if (path.closed)
        validatePlanar(Line{path.points.back(), path.points.front()});
}

/// 用两个对角点构造轴对齐的闭合矩形。
/// @param a 第一对角点。
/// @param b 第二对角点。
Polyline rectangle(Point3d a, Point3d b)
{
    Polyline result{{a, {b.x, a.y}, b, {a.x, b.y}}, true};
    validatePlanar(result);
    return result;
}

/// 将拾取点约束到过基点的水平线或垂直线。
/// @param base 正交基点。
/// @param point 待约束的二维点。
Point3d orthogonal(Point3d base, Point3d point)
{
    checkPoint(base);
    checkPoint(point);
    if (std::abs(point.x - base.x) >= std::abs(point.y - base.y))
        point.y = base.y;
    else
        point.x = base.x;
    return point;
}
} // namespace agentcad
