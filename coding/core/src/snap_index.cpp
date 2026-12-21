#include <algorithm>
#include <cmath>
#include <agentcad/core/snap_index.h>
#include <stdexcept>

namespace agentcad
{
namespace
{
/// 计算两点在 XY 平面的距离。
/// @param a 第一点。
/// @param b 第二点。
double distance(Point3d a, Point3d b)
{
    return std::hypot(a.x - b.x, a.y - b.y);
}

/// 判断点的极角是否落在圆弧的扫角内。
/// @param arc 限定角度范围的圆弧。
/// @param p 供判断极角的候选点。
bool onArc(const Arc &arc, Point3d p)
{
    const auto angle = positiveAngle(std::atan2(p.y - arc.center.y, p.x - arc.center.x) - arc.start);
    return angle <= arc.sweep + 1e-12 || angle >= 2 * pi - 1e-12;
}

struct Direction
{
    double x, y;

    /// 从给定点沿当前方向前进指定距离。
    /// @param p 参照点。
    /// @param d 沿当前单位方向的有符号距离。
    Point3d along(Point3d p, double d) const
    {
        return {p.x + x * d, p.y + y * d};
    }

    /// 把从起点到终点的向量投影到当前方向。
    /// @param a 向量起点。
    /// @param b 向量终点。
    double project(Point3d a, Point3d b) const
    {
        return x * (b.x - a.x) + y * (b.y - a.y);
    }

    /// 计算从起点到终点的向量对当前方向的有符号垂距。
    /// @param a 比较向量起点。
    /// @param b 比较向量终点。
    double cross(Point3d a, Point3d b) const
    {
        return x * (b.y - a.y) - y * (b.x - a.x);
    }
};

/// 求两点连线的二维单位方向。
/// @param a 连线起点。
/// @param b 连线终点。
Direction unit(Point3d a, Point3d b)
{
    const double n = distance(a, b);
    return {(b.x - a.x) / n, (b.y - a.y) / n};
}
} // namespace

/// 返回脚本和界面捕捉类型映射使用的名称。
const char *SnapHit::name() const
{
    static constexpr const char *names[] = {"endpoint", "intersection", "center", "midpoint", "quadrant", "perpendicular"};
    return names[static_cast<int>(kind)];
}

/// 校验候选点是否处于有限边界和可用的圆弧范围内。
/// @param p 待过滤的交点或垂足。
bool SnapIndex::Edge::contains(Point3d p) const
{
    return p.x >= left - distanceTolerance && p.x <= right + distanceTolerance && p.y >= bottom - distanceTolerance &&
           p.y <= top + distanceTolerance && (!arc || onArc(*arc, p));
}

/// 从可见二维几何提取特征点和可求交的边界。
/// @param model 建索引使用的模型快照。
SnapIndex::SnapIndex(const ModelSnapshot &model)
{
    // 把有效线段的端点、中点与包围范围加入捕捉索引。
    // 参数 a 为线段起点，b 为线段终点。
    auto segment = [&](Point3d a, Point3d b)
    {
        if (!(distance(a, b) > distanceTolerance))
            return;
        points_.push_back({a, SnapKind::Endpoint});
        points_.push_back({b, SnapKind::Endpoint});
        points_.push_back({{a.x + (b.x - a.x) / 2, a.y + (b.y - a.y) / 2}, SnapKind::Midpoint});
        edges_.push_back({a, b, {}, std::min(a.x, b.x), std::max(a.x, b.x), std::min(a.y, b.y), std::max(a.y, b.y)});
    };
    // 登记圆和圆弧的圆心、可用象限点，以及圆弧的端点和中点。
    // 参数 arc 为用于建立索引的圆弧，整圆由完整扫角表示。
    auto circular = [&](const Arc &arc)
    {
        const auto c = arc.center;
        const auto r = arc.radius;
        if (!(r > distanceTolerance))
            return;
        points_.push_back({c, SnapKind::Center});
        if (arc.sweep < 2 * pi)
        {
            points_.push_back({arcPoint(arc, 0), SnapKind::Endpoint});
            points_.push_back({arcPoint(arc, 1), SnapKind::Endpoint});
            points_.push_back({arcPoint(arc, 0.5), SnapKind::Midpoint});
        }
        for (auto p : {Point3d{c.x + r, c.y}, Point3d{c.x - r, c.y}, Point3d{c.x, c.y + r}, Point3d{c.x, c.y - r}})
            if (onArc(arc, p))
                points_.push_back({p, SnapKind::Quadrant});
        edges_.push_back({{}, {}, arc, c.x - r, c.x + r, c.y - r, c.y + r});
    };
    for (const auto &[id, info] : model.entities)
    {
        if (!model.visible(id) || !info.planar())
            continue;
        if (auto *line = std::get_if<Line>(&info.geometry))
            segment(line->start, line->end);
        else if (auto *circle = std::get_if<Circle>(&info.geometry))
            circular({circle->center, circle->radius, 0, 2 * pi});
        else if (auto *arc = std::get_if<Arc>(&info.geometry))
            circular(*arc);
        else if (auto *t = std::get_if<TextLabel>(&info.geometry))
            points_.push_back({t->position, SnapKind::Endpoint});
        else if (auto *b = std::get_if<BlockInstance>(&info.geometry))
            points_.push_back({b->position, SnapKind::Endpoint});
        else if (auto *d = std::get_if<Dimension>(&info.geometry))
        {
            points_.push_back(
                {d->first, d->kind == DimensionKind::Diameter || d->kind == DimensionKind::Radius ? SnapKind::Center : SnapKind::Endpoint});
            points_.push_back({d->second, SnapKind::Endpoint});
        }
        else if (auto *path = std::get_if<Polyline>(&info.geometry))
        {
            for (std::size_t i = 1; i < path->points.size(); ++i)
                segment(path->points[i - 1], path->points[i]);
            if (path->closed && path->points.size() > 2)
                segment(path->points.back(), path->points.front());
        }
    }
    // 按候选点的 X 坐标排序，以便后续用公差限制查询范围。
    // 参数 a 为第一个捕捉候选，b 为第二个捕捉候选。
    std::sort(points_.begin(), points_.end(), [](auto &a, auto &b) { return a.point.x < b.point.x; });
    // 按边界最小 X 坐标排序，便于构建边界查询索引。
    // 参数 a 为第一条索引边界，b 为第二条索引边界。
    std::sort(edges_.begin(), edges_.end(), [](auto &a, auto &b) { return a.left < b.left; });
    // 左端点排序后，累计最大右端点，查询时仍能找到从远处延伸到光标附近的长边。
    for (const auto &edge : edges_)
        maxRight_.push_back(maxRight_.empty() ? edge.right : std::max(edge.right, maxRight_.back()));
}

/// 找出光标公差内最近的捕捉结果，并按基点计算垂足。
/// @param cursor 光标的模型坐标。
/// @param tolerance 捕捉距离，使用模型单位。
/// @param base 可选的绘图基点。
std::optional<SnapHit> SnapIndex::nearest(Point3d cursor, double tolerance, std::optional<Point3d> base) const
{
    // 检查点是否在 XY 平面上，且坐标适用二维捕捉计算。
    // 参数 p 为待检查的模型点。
    auto valid = [](Point3d p) { return p.z == 0 && std::isfinite(p.x) && std::isfinite(p.y); };
    if (!valid(cursor) || (base && !valid(*base)) || !std::isfinite(tolerance) || tolerance <= 0)
        throw std::invalid_argument("捕捉需要二维坐标和正公差");
    std::optional<SnapHit> result;
    double best = tolerance;
    // 按距离更新最近捕捉候选，距离相同时按捕捉类型顺序选择。
    // 参数 p 为候选捕捉位置，kind 为候选捕捉类型。
    auto consider = [&](Point3d p, SnapKind kind)
    {
        const auto d = distance(cursor, p);
        if (d <= tolerance && (!result || d < best - distanceTolerance || (std::abs(d - best) <= distanceTolerance && kind < result->kind)))
        {
            best = d;
            result = SnapHit{p, kind};
        }
    };
    // 比较候选点 X 坐标与查询左界，找出需要检查的第一个点。
    // 参数 item 为按 X 坐标排序的捕捉候选，x 为查询范围的最小 X 坐标。
    auto it = std::lower_bound(points_.begin(), points_.end(), cursor.x - tolerance, [](auto &item, double x) { return item.point.x < x; });
    for (; it != points_.end() && it->point.x <= cursor.x + tolerance; ++it)
        consider(it->point, it->kind);
    if (best <= distanceTolerance && result && result->kind == SnapKind::Endpoint)
        return result;

    // 先按区间和垂距缩小候选集，再对光标附近的有限曲线求交。绝不把延长线当成实际交点。
    std::vector<const Edge *> local;
    auto begin = std::lower_bound(maxRight_.begin(), maxRight_.end(), cursor.x - tolerance);
    for (std::size_t i = begin - maxRight_.begin(); i < edges_.size(); ++i)
    {
        const auto &edge = edges_[i];
        if (edge.left > cursor.x + tolerance)
            break;
        if (edge.right < cursor.x - tolerance || edge.bottom > cursor.y + tolerance || edge.top < cursor.y - tolerance)
            continue;
        if (edge.arc)
        {
            const auto &arc = *edge.arc;
            if (std::abs(distance(cursor, arc.center) - arc.radius) > tolerance)
                continue;
            if (base && distance(arc.center, *base) > distanceTolerance)
            {
                const auto radial = unit(arc.center, *base);
                for (double r : {arc.radius, -arc.radius})
                {
                    const auto foot = radial.along(arc.center, r);
                    if (edge.contains(foot) && distance(foot, *base) > distanceTolerance)
                        consider(foot, SnapKind::Perpendicular);
                }
            }
        }
        else
        {
            auto u = unit(edge.start, edge.end);
            if (std::abs(u.cross(edge.start, cursor)) > tolerance)
                continue;
            if (base)
            {
                auto foot = u.along(edge.start, u.project(edge.start, *base));
                if (edge.contains(foot) && distance(foot, *base) > distanceTolerance)
                    consider(foot, SnapKind::Perpendicular);
            }
        }
        local.push_back(&edge);
    }
    for (std::size_t i = 0; i < local.size(); ++i)
        for (std::size_t j = 0; j < i; ++j)
        {
            auto a = local[i], b = local[j];
            if (a->arc && !b->arc)
                std::swap(a, b);
            // 确认交点在两条有限边界内，再把它作为捕捉候选。
            // 参数 point 为待检查的交点。
            auto hit = [&](Point3d point)
            {
                if (a->contains(point) && b->contains(point))
                    consider(point, SnapKind::Intersection);
            };
            if (!b->arc)
            {
                const auto u = unit(a->start, a->end), v = unit(b->start, b->end);
                const auto det = u.x * v.y - u.y * v.x;
                if (std::abs(det) > 1e-14)
                    hit(u.along(a->start, v.cross(b->start, a->start) / det));
                continue;
            }
            const auto &circle = *b->arc;
            Point3d foot;
            Direction dir;
            double d;
            if (!a->arc)
            {
                dir = unit(a->start, a->end);
                foot = dir.along(a->start, dir.project(a->start, circle.center));
                d = distance(foot, circle.center);
            }
            else
            {
                const auto centers = distance(circle.center, a->arc->center);
                if (centers <= distanceTolerance)
                    continue;
                const auto u = unit(circle.center, a->arc->center);
                d = (centers * centers + circle.radius * circle.radius - a->arc->radius * a->arc->radius) / (2 * centers);
                foot = u.along(circle.center, d);
                dir = {-u.y, u.x};
            }
            if (std::abs(d) > circle.radius + distanceTolerance)
                continue;
            const auto half = std::sqrt(std::max(0.0, (circle.radius - d) * (circle.radius + d)));
            hit(dir.along(foot, half));
            if (half > distanceTolerance)
                hit(dir.along(foot, -half));
        }
    return result;
}
} // namespace agentcad
