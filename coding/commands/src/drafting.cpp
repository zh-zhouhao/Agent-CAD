#include <algorithm>
#include <cmath>
#include <limits>
#include <agentcad/commands/drafting.h>
#include <stdexcept>

namespace agentcad::drafting
{
namespace
{
/// 校验阵列选集和总副本数，防止空操作和过大批次。
/// @param ids 要复制的实体句柄。
/// @param positions 含原件的阵列位置数。
void countCheck(const Handles &ids, std::int64_t positions)
{
    if (ids.empty())
        throw std::invalid_argument("请先选择要编辑的对象");
    if (positions < 2 || positions > 10001 || ids.size() > 10000u / static_cast<std::size_t>(positions - 1))
        throw std::invalid_argument("请生成 1 至 10000 个副本");
}

/// 拒绝带高程或含非有限数值的二维输入点。
/// @param p 待校验的模型点。
void planar(Point3d p)
{
    if (!std::isfinite(p.x) || !std::isfinite(p.y) || p.z != 0)
        throw std::invalid_argument("请使用有效平面坐标");
}

/// 从快照取得可见且可用于二维编辑的对象。
/// @param model 模型快照。
/// @param id 实体句柄。
const EntityInfo &entity(const ModelSnapshot &model, Handle id)
{
    if (!model.visible(id) || !model.entities.at(id).planar())
        throw std::invalid_argument("请选择可见平面对象");
    return model.entities.at(id);
}

/// 取出并校验供制图运算使用的二维直线。
/// @param model 模型快照。
/// @param id 直线实体句柄。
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

/// 求从一个二维点指向另一个点的向量。
/// @param p 终点。
/// @param q 起点。
Vec diff(Point3d p, Point3d q)
{
    return {p.x - q.x, p.y - q.y};
}

/// 按给定方向和步长平移二维点。
/// @param p 原点。
/// @param u 二维方向向量。
/// @param t 沿向量的倍率。
Point3d shift(Point3d p, Vec u, double t)
{
    return {p.x + t * u.x, p.y + t * u.y};
}

/// 计算两个二维向量的点积。
/// @param a 第一向量。
/// @param b 第二向量。
double dot(Vec a, Vec b)
{
    return a.x * b.x + a.y * b.y;
}

/// 计算二维叉积的 Z 分量，用于判断转向。
/// @param a 第一向量。
/// @param b 第二向量。
double cross(Vec a, Vec b)
{
    return a.x * b.y - a.y * b.x;
}

/// 求二维向量的欧氏长度。
/// @param u 待测向量。
double length(Vec u)
{
    return std::hypot(u.x, u.y);
}

/// 把非退化二维向量归一化。
/// @param v 原向量。
Vec unit(Vec v)
{
    double k = length(v);
    if (!(k > distanceTolerance) || !std::isfinite(k))
        throw std::invalid_argument("无法确定直线方向");
    return {v.x / k, v.y / k};
}

/// 求直线由起点指向终点的单位向量。
/// @param l 提供两个端点的直线。
Vec direction(Line l)
{
    return unit(diff(l.end, l.start));
}

/// 返回给定二维向量的反向向量。
/// @param u 原方向向量。
Vec reverse(Vec u)
{
    return {-u.x, -u.y};
}
} // namespace

/// 生成选集沿指定轴镜像的编辑批次。
/// @param ids 待镜像实体。
/// @param a 轴线上第一点。
/// @param b 轴线上第二点。
Batch mirror(const Handles &ids, Point3d a, Point3d b)
{
    validatePlanar(Line{a, b});
    if (ids.empty())
        throw std::invalid_argument("请先选择镜像对象");
    Batch result;
    for (auto id : ids)
        result.push_back(MirrorEntity{id, a, b});
    return result;
}

/// 为矩形阵列逐个生成副本，保留原件所在位置。
/// @param ids 源实体句柄。
/// @param rows 总行数。
/// @param columns 总列数。
/// @param dx 列沿 X 的间距。
/// @param dy 行沿 Y 的间距。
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
                    result.push_back(CopyEntity{id, {dx * c, dy * r}});
    return result;
}

/// 生成绕基点布置的环形阵列副本。
/// @param ids 源实体句柄。
/// @param base 阵列中心。
/// @param count 包括原件的总实例数。
/// @param degrees 有符号阵列角度，单位为度。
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
            result.push_back(CopyEntity{id, {}, base, i * step});
    return result;
}

/// 把点选的一端延长到最近有效边界，生成几何替换请求。
/// @param model 模型快照。
/// @param target 待延伸直线的句柄。
/// @param edges 候选边界句柄。
/// @param pick 用于判断延伸端的拾取点。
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
    // 用最近的有效正向交点更新延伸距离。
    // 参数 t 为交点在单位延伸方向上的有符号距离。
    auto candidate = [&](double t)
    {
        if (t > distanceTolerance && t < best)
            best = t;
    };
    // 仅延长目标射线，不能把边界的无限延长线误当成真实边界。
    // 计算射线与有限线段的交点，再提交有效候选。
    // 参数 a 为线段起点，b 为线段终点。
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
    // 求延伸射线与支撑圆的交点，有圆弧约束时检查扫角范围。
    // 参数 center 为支撑圆圆心，radius 为支撑圆半径，arc 为可选的圆弧范围。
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
    return {SetGeometry{target, source}};
}

/// 按拾取侧裁切或延伸两条直线，并在切点间生成圆角。
/// @param model 模型快照。
/// @param a 第一条直线句柄。
/// @param pickA 第一条直线上要保留的一侧。
/// @param b 第二条直线句柄。
/// @param pickB 第二条直线上要保留的一侧。
/// @param radius 圆角半径，零表示直接接合。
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
    // 按点击点所在的一侧确定从交点出发的保留方向。
    // 参数 p 为用户点击的模型点，dir 为待判定正负方向的单位向量。
    auto side = [&](Point3d p, Vec dir)
    {
        auto t = dot(diff(p, corner), dir);
        if (std::abs(t) <= distanceTolerance)
            throw std::invalid_argument("请避开交点，点击要保留的一侧");
        return t < 0 ? reverse(dir) : dir;
    };
    u = side(pickA, u);
    v = side(pickB, v);
    // 切点位于两条保留射线上，距交点为半径除以半夹角的正切。半径为零时只接合直线。
    double half = std::atan2(std::abs(cross(u, v)), dot(u, v)) / 2;
    double tangent = radius / std::tan(half);
    Batch result;
    // 把线段近端裁到圆角切点，并把有效修改加入编辑批次。
    // 参数 id 为待编辑线段的句柄，l 为待裁剪线段，dir 为从交点朝保留侧的单位向量。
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
            result.push_back(SetGeometry{id, l});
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
        result.push_back(AddArc{arc, model.entities.at(a).layer});
    }
    return result;
}
} // namespace agentcad::drafting
