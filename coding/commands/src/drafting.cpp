#include <algorithm>
#include <cmath>
#include <limits>
#include <pythonoda/commands/drafting.h>
#include <stdexcept>

namespace pythonoda::drafting
{
namespace
{
void countCheck(const Handles &ids, std::int64_t positions)
{
    if (ids.empty())
        throw std::invalid_argument("请先选择要编辑的对象");
    if (positions < 2 || positions > 10001 || ids.size() > 10000u / static_cast<std::size_t>(positions - 1))
        throw std::invalid_argument("请生成 1 至 10000 个副本");
}

void planar(Point3d p)
{
    if (!std::isfinite(p.x) || !std::isfinite(p.y) || p.z != 0)
        throw std::invalid_argument("请使用有效平面坐标");
}

const EntityInfo &entity(const ModelSnapshot &model, Handle id)
{
    if (!model.visible(id) || !model.entities.at(id).planar())
        throw std::invalid_argument("请选择可见平面对象");
    return model.entities.at(id);
}

Line line(const ModelSnapshot &model, Handle id)
{
    auto *v = std::get_if<Line>(&entity(model, id).geometry);
    if (!v)
        throw std::invalid_argument("目标必须是直线");
    validatePlanar(*v);
    return *v;
}

struct Vec
{
    double x, y;
};

Vec diff(Point3d p, Point3d q)
{
    return {p.x - q.x, p.y - q.y};
}

Point3d shift(Point3d p, Vec u, double t)
{
    return {p.x + t * u.x, p.y + t * u.y};
}

double dot(Vec a, Vec b)
{
    return a.x * b.x + a.y * b.y;
}

double cross(Vec a, Vec b)
{
    return a.x * b.y - a.y * b.x;
}

double length(Vec u)
{
    return std::hypot(u.x, u.y);
}

Vec unit(Vec v)
{
    double k = length(v);
    if (!(k > distanceTolerance) || !std::isfinite(k))
        throw std::invalid_argument("无法确定直线方向");
    return {v.x / k, v.y / k};
}

Vec direction(Line l)
{
    return unit(diff(l.end, l.start));
}

Vec reverse(Vec u)
{
    return {-u.x, -u.y};
}
} // namespace

Batch mirror(const Handles &ids, Point3d a, Point3d b)
{
    validatePlanar(Line{a, b});
    if (ids.empty())
        throw std::invalid_argument("请先选择镜像对象");
    Batch result;
    for (auto id : ids)
        result.push_back(oda::MirrorEntity{id, a, b});
    return result;
}

Batch rectangular(const Handles &ids, int rows, int columns, double dx, double dy)
{
    if (rows <= 0 || columns <= 0 || !std::isfinite(dx) || !std::isfinite(dy) || (rows > 1 && std::abs(dy) <= distanceTolerance) ||
        (columns > 1 && std::abs(dx) <= distanceTolerance))
        throw std::invalid_argument("行列数必须为正整数，重复方向的间距不能为零");
    countCheck(ids, std::int64_t(rows) * columns);
    Batch result;
    for (int r = 0; r < rows; ++r)
        for (int c = 0; c < columns; ++c)
            if (r || c)
                for (auto id : ids)
                    result.push_back(oda::CopyEntity{id, {dx * c, dy * r}});
    return result;
}

Batch polar(const Handles &ids, Point3d base, int count, double degrees)
{
    planar(base);
    countCheck(ids, count);
    if (!std::isfinite(degrees) || std::abs(degrees) > 360 || std::abs(degrees) <= distanceTolerance)
        throw std::invalid_argument("阵列角度应在 ±360° 内且不能为零");
    // 整周不重复起点，非整周则包含两个端点。
    double step = degrees / (std::abs(degrees) == 360 ? count : count - 1);
    Batch result;
    for (int i = 1; i < count; ++i)
        for (auto id : ids)
            result.push_back(oda::CopyEntity{id, {}, base, i * step});
    return result;
}

Batch extend(const ModelSnapshot &model, Handle target, const Handles &edges, Point3d pick)
{
    planar(pick);
    auto source = line(model, target);
    auto distA = length(diff(pick, source.start)), distB = length(diff(pick, source.end));
    if (std::abs(distA - distB) <= distanceTolerance)
        throw std::invalid_argument("请靠近要延伸的端点拾取");
    bool first = distA < distB;
    auto &origin = first ? source.start : source.end;
    Vec u = first ? reverse(direction(source)) : direction(source);
    double best = std::numeric_limits<double>::infinity();
    auto candidate = [&](double t)
    {
        if (t > distanceTolerance && t < best)
            best = t;
    };
    // 仅延长目标射线，不能把边界的无限延长线误当成真实边界。
    auto segment = [&](Point3d a, Point3d b)
    {
        auto v = diff(b, a);
        const auto den = cross(u, v);
        if (std::abs(den) <= 1e-12 * length(v))
            return;
        auto w = diff(a, origin);
        const auto s = cross(w, u) / den;
        if (s >= -1e-12 && s <= 1 + 1e-12)
            candidate(cross(w, v) / den);
    };
    auto circular = [&](Point3d center, double radius, const Arc *arc)
    {
        auto v = diff(center, origin);
        double h = std::abs(cross(v, u));
        if (h > radius + distanceTolerance)
            return;
        const double dx = std::sqrt(std::max(0.0, (radius - h) * (radius + h)));
        for (double t : {dot(v, u) - dx, dot(v, u) + dx})
        {
            if (arc)
            {
                auto q = diff(shift(origin, u, t), center);
                const auto a = positiveAngle(std::atan2(q.y, q.x) - arc->start);
                if (a > arc->sweep + 1e-10 && a < 2 * pi - 1e-10)
                    continue;
            }
            candidate(t);
        }
    };
    for (auto id : edges)
    {
        if (id == target)
            throw std::invalid_argument("目标不能同时作为延伸边界");
        const auto &g = entity(model, id).geometry;
        if (auto *l = std::get_if<Line>(&g))
            segment(l->start, l->end);
        else if (auto *p = std::get_if<Polyline>(&g))
        {
            for (size_t i = 1; i < p->points.size(); ++i)
                segment(p->points[i - 1], p->points[i]);
            if (p->closed && p->points.size() > 1)
                segment(p->points.back(), p->points.front());
        }
        else if (auto *c = std::get_if<Circle>(&g))
            circular(c->center, c->radius, nullptr);
        else if (auto *a = std::get_if<Arc>(&g))
            circular(a->center, a->radius, a);
        else
            throw std::invalid_argument("边界仅支持直线、圆、圆弧和直线段多段线");
    }
    if (!std::isfinite(best))
        throw std::invalid_argument("延伸方向上没有可用边界");
    origin = shift(origin, u, best);
    validatePlanar(source);
    return {oda::SetGeometry{target, source}};
}

Batch fillet(const ModelSnapshot &model, Handle a, Point3d pickA, Handle b, Point3d pickB, double radius)
{
    planar(pickA);
    planar(pickB);
    if (a == b || !std::isfinite(radius) || radius < 0)
        throw std::invalid_argument("请选择两条不同直线并指定非负圆角半径");
    auto la = line(model, a), lb = line(model, b);
    auto u = direction(la), v = direction(lb);
    double den = cross(u, v);
    if (std::abs(den) < 1e-10)
        throw std::invalid_argument("平行直线不能生成圆角");
    auto corner = shift(la.start, u, cross(diff(lb.start, la.start), v) / den);
    // 拾取侧决定保留的射线。即使两线未相交，也可先延伸到切点。
    auto side = [&](Point3d p, Vec dir)
    {
        auto t = dot(diff(p, corner), dir);
        if (std::abs(t) <= distanceTolerance)
            throw std::invalid_argument("请避开交点，点击要保留的一侧");
        return t < 0 ? reverse(dir) : dir;
    };
    u = side(pickA, u);
    v = side(pickB, v);
    double half = std::atan2(std::abs(cross(u, v)), dot(u, v)) / 2;
    double tangent = radius / std::tan(half);
    Batch result;
    auto cut = [&](Handle id, Line l, Vec dir)
    {
        double s = dot(diff(l.start, corner), dir), e = dot(diff(l.end, corner), dir);
        if (std::max(s, e) <= tangent + distanceTolerance)
            throw std::invalid_argument("圆角过大或所选侧长度不足");
        auto &nearEnd = s < e ? l.start : l.end;
        auto point = shift(corner, dir, tangent);
        if (length(diff(nearEnd, point)) > distanceTolerance)
        {
            nearEnd = point;
            validatePlanar(l);
            result.push_back(oda::SetGeometry{id, l});
        }
        return point;
    };
    auto p = cut(a, la, u), q = cut(b, lb, v);
    if (radius > 0)
    {
        auto center = shift(corner, unit({u.x + v.x, u.y + v.y}), radius / std::sin(half));
        auto start = diff(p, center), end = diff(q, center);
        if (cross(start, end) < 0)
            std::swap(start, end);
        Arc arc{center, radius, positiveAngle(std::atan2(start.y, start.x)), pi - 2 * half};
        validatePlanar(arc);
        result.push_back(oda::AddArc{arc, model.entities.at(a).layer});
    }
    return result;
}
} // namespace pythonoda::drafting
