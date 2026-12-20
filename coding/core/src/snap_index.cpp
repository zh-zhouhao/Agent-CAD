#include <algorithm>
#include <cmath>
#include <pythonoda/core/snap_index.h>
#include <stdexcept>

namespace pythonoda
{
namespace
{
double distance(Point3d a, Point3d b)
{
    return std::hypot(a.x - b.x, a.y - b.y);
}

bool onArc(const Arc &arc, Point3d p)
{
    const auto angle = positiveAngle(std::atan2(p.y - arc.center.y, p.x - arc.center.x) - arc.start);
    return angle <= arc.sweep + 1e-12 || angle >= 2 * pi - 1e-12;
}

struct Direction
{
    double x, y;

    Point3d along(Point3d p, double d) const
    {
        return {p.x + x * d, p.y + y * d};
    }

    double project(Point3d a, Point3d b) const
    {
        return x * (b.x - a.x) + y * (b.y - a.y);
    }

    double cross(Point3d a, Point3d b) const
    {
        return x * (b.y - a.y) - y * (b.x - a.x);
    }
};

Direction unit(Point3d a, Point3d b)
{
    const double n = distance(a, b);
    return {(b.x - a.x) / n, (b.y - a.y) / n};
}
} // namespace

const char *SnapHit::name() const
{
    static constexpr const char *names[] = {"endpoint", "intersection", "center", "midpoint", "quadrant", "perpendicular"};
    return names[static_cast<int>(kind)];
}

bool SnapIndex::Edge::contains(Point3d p) const
{
    return p.x >= left - distanceTolerance && p.x <= right + distanceTolerance && p.y >= bottom - distanceTolerance &&
           p.y <= top + distanceTolerance && (!arc || onArc(*arc, p));
}

SnapIndex::SnapIndex(const ModelSnapshot &model)
{
    auto segment = [&](Point3d a, Point3d b)
    {
        if (!(distance(a, b) > distanceTolerance))
            return;
        points_.push_back({a, SnapKind::Endpoint});
        points_.push_back({b, SnapKind::Endpoint});
        points_.push_back({{a.x + (b.x - a.x) / 2, a.y + (b.y - a.y) / 2}, SnapKind::Midpoint});
        edges_.push_back({a, b, {}, std::min(a.x, b.x), std::max(a.x, b.x), std::min(a.y, b.y), std::max(a.y, b.y)});
    };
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
    std::sort(points_.begin(), points_.end(), [](auto &a, auto &b) { return a.point.x < b.point.x; });
    std::sort(edges_.begin(), edges_.end(), [](auto &a, auto &b) { return a.left < b.left; });
    for (const auto &edge : edges_)
        maxRight_.push_back(maxRight_.empty() ? edge.right : std::max(edge.right, maxRight_.back()));
}

std::optional<SnapHit> SnapIndex::nearest(Point3d cursor, double tolerance, std::optional<Point3d> base) const
{
    auto valid = [](Point3d p) { return p.z == 0 && std::isfinite(p.x) && std::isfinite(p.y); };
    if (!valid(cursor) || (base && !valid(*base)) || !std::isfinite(tolerance) || tolerance <= 0)
        throw std::invalid_argument("捕捉需要二维坐标和正公差");
    std::optional<SnapHit> result;
    double best = tolerance;
    auto consider = [&](Point3d p, SnapKind kind)
    {
        const auto d = distance(cursor, p);
        if (d <= tolerance && (!result || d < best - distanceTolerance || (std::abs(d - best) <= distanceTolerance && kind < result->kind)))
        {
            best = d;
            result = SnapHit{p, kind};
        }
    };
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
} // namespace pythonoda
