#include <pythonoda/core/geometry.h>

#include <cmath>
#include <stdexcept>

namespace pythonoda
{
namespace
{
void checkPoint(Point3d p)
{
    if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z))
        throw std::invalid_argument("Coordinates must be finite");
    if (p.z != 0)
        throw std::invalid_argument("Editing requires zero elevation");
}

void checkNormal(Vector3d normal)
{
    if (normal.x != 0 || normal.y != 0 || normal.z != 1)
        throw std::invalid_argument("Editing requires a positive unit Z normal");
}
} // namespace

void validatePlanar(const Line &line)
{
    checkPoint(line.start);
    checkPoint(line.end);
    checkNormal(line.normal);
    const auto length = std::hypot(line.end.x - line.start.x, line.end.y - line.start.y);
    if (!std::isfinite(length) || length <= distanceTolerance)
        throw std::invalid_argument("Line length must be finite and greater than tolerance");
}

void validatePlanar(const Circle &circle)
{
    checkPoint(circle.center);
    checkNormal(circle.normal);
    if (!std::isfinite(circle.radius) || circle.radius <= distanceTolerance)
        throw std::invalid_argument("Circle radius must be finite and greater than tolerance");
}

double positiveAngle(double radians)
{
    const double angle = std::fmod(radians, 2 * pi);
    return angle < 0 ? angle + 2 * pi : angle;
}

Point3d arcPoint(const Arc &arc, double fraction)
{
    const double a = arc.start + fraction * arc.sweep;
    return {arc.center.x + arc.radius * std::cos(a), arc.center.y + arc.radius * std::sin(a), arc.center.z};
}

void validatePlanar(const Arc &arc)
{
    validatePlanar(Circle{arc.center, arc.radius, arc.normal});
    if (!std::isfinite(arc.start) || !(arc.sweep > 0 && arc.sweep < 2 * pi) || arc.radius * arc.sweep <= distanceTolerance)
        throw std::invalid_argument("圆弧角度无效");
}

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
    if (cross < 0)
        std::swap(a, c);
    auto angle = [&](Point3d p) { return std::atan2(p.y - center.y, p.x - center.x); };
    Arc result{center, std::hypot(center.x - a.x, center.y - a.y), positiveAngle(angle(a)), positiveAngle(angle(c) - angle(a))};
    validatePlanar(result);
    return result;
}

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

Polyline rectangle(Point3d a, Point3d b)
{
    Polyline result{{a, {b.x, a.y}, b, {a.x, b.y}}, true};
    validatePlanar(result);
    return result;
}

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
} // namespace pythonoda
