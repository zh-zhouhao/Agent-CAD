#include "model.h"
#include <QLineF>
#include <algorithm>
#include <cmath>
#include <limits>

namespace agentcad::occt
{
namespace
{
constexpr double eps = 1e-9;

/// 提取模型点的 XY 坐标供平面曲线运算。
/// @param p 原模型点。
QPointF xy(Point3d p)
{
    return {p.x, p.y};
}

/// 将二维坐标转换为零高程的模型点。
/// @param p 二维坐标。
Point3d point(QPointF p)
{
    return {p.x(), p.y()};
}

/// 计算二向量叉积的 Z 分量。
/// @param a 第一向量。
/// @param b 第二向量。
double cross(QPointF a, QPointF b)
{
    return a.x() * b.y() - a.y() * b.x();
}

/// 计算二维向量的长度。
/// @param a 待测向量。
double length(QPointF a)
{
    return std::hypot(a.x(), a.y());
}

/// 求给定方向左侧的单位法向。
/// @param d 线段方向。
QPointF normal(QPointF d)
{
    return QPointF(d.y(), -d.x()) / length(d);
}

// 用分段参数保留多段线的折点。每段占一个单位区间，圆弧按扫角归一化。
struct Span
{
    QPointF start, end;
    Arc arc{};

    /// 判断当前曲线段是否由圆或圆弧表示。
    bool round() const
    {
        return arc.radius > 0;
    }

    /// 按曲线段的参数返回实际坐标。
    /// @param t 段内参数，零和一对应两端。
    QPointF at(double t) const
    {
        return round() ? xy(arcPoint(arc, t)) : start + t * (end - start);
    }

    /// 将平面点转换为曲线段上的相对参数。
    /// @param p 候选曲线点。
    double param(QPointF p) const
    {
        if (round())
        {
            auto v = p - xy(arc.center);
            if (length(p - start) < eps)
                return 0;
            return positiveAngle(std::atan2(v.y(), v.x()) - arc.start) / arc.sweep;
        }
        const auto u = end - start;
        return QPointF::dotProduct(p - start, u) / QPointF::dotProduct(u, u);
    }
};

struct Curve
{
    std::vector<Span> spans;
    bool closed = false;

    /// 把可编辑平面实体转换为用于求交和取点的分段曲线。
    /// @param e 源实体和几何描述。
    explicit Curve(const EntityInfo &e)
    {
        if (auto line = std::get_if<Line>(&e.geometry))
            spans.push_back({xy(line->start), xy(line->end)});
        else if (auto poly = std::get_if<Polyline>(&e.geometry))
        {
            closed = poly->closed;
            const auto n = poly->points.size();
            for (size_t i = 0; i < n - 1 + closed; ++i)
                spans.push_back({xy(poly->points[i]), xy(poly->points[(i + 1) % n])});
        }
        else
        {
            Arc a;
            if (auto circle = std::get_if<Circle>(&e.geometry))
            {
                a = {circle->center, circle->radius, 0, 2 * pi};
                closed = true;
            }
            else if (auto arc = std::get_if<Arc>(&e.geometry))
                a = *arc;
            else
                throw std::invalid_argument("请选择直线、圆弧、圆或多段线");
            spans.push_back({xy(arcPoint(a, 0)), xy(arcPoint(a, 1)), a});
        }
    }

    /// 找出最近的曲线段索引和该段上的相对参数。
    /// @param p 模型空间的拾取点。
    std::pair<size_t, double> nearest(Point3d p) const
    {
        checkPoint(p);
        double best = std::numeric_limits<double>::infinity();
        std::pair<size_t, double> found{};
        for (size_t i = 0; i < spans.size(); ++i)
        {
            const auto &s = spans[i];
            auto t = s.param(xy(p));
            if (s.round() && length(xy(p) - xy(s.arc.center)) < eps)
                throw std::invalid_argument("请在圆周附近选点");
            if (s.round() && t > 1)
                t = length(s.start - xy(p)) < length(s.end - xy(p)) ? 0 : 1;
            t = std::clamp(t, 0.0, 1.0);
            const auto dist = length(s.at(t) - xy(p));
            if (dist < best)
            {
                best = dist;
                found = {i, t};
            }
        }
        return found;
    }

    /// 在整条曲线的分段参数域内取点。
    /// @param t 分段参数，整数部分表示段索引。
    QPointF at(double t) const
    {
        const auto i = static_cast<size_t>(std::floor(t));
        if (!closed && i >= spans.size())
            return spans.back().end;
        return spans[i % spans.size()].at(t - i);
    }
};

// 先求支撑曲线交点，再用两端参数过滤，避免把边界延长线误作刀具。
/// 计算两段支撑曲线的交点，供调用者筛选有限段。
/// @param a 第一曲线段。
/// @param b 第二曲线段。
std::vector<QPointF> intersections(const Span &a, const Span &b)
{
    if (!a.round() && !b.round())
    {
        auto u = a.end - a.start, v = b.end - b.start;
        const auto det = cross(u, v);
        if (std::abs(det) < 1e-13 * length(u) * length(v))
            return {};
        return {a.start + u * (cross(b.start - a.start, v) / det)};
    }
    if (!a.round())
        return intersections(b, a);
    auto c = xy(a.arc.center);
    double r = a.arc.radius;
    QPointF foot, direction;
    if (b.round())
    {
        auto u = xy(b.arc.center) - c;
        double d = length(u);
        if (d < eps)
            return {};
        foot = c + u * ((r * r - b.arc.radius * b.arc.radius + d * d) / (2 * d * d));
        direction = normal(u);
    }
    else
    {
        foot = b.at(b.param(c));
        direction = (b.end - b.start) / length(b.end - b.start);
    }
    double h2 = r * r - QPointF::dotProduct(foot - c, foot - c);
    if (h2 < 0)
        return {};
    auto delta = std::sqrt(h2) * direction;
    return {foot + delta, foot - delta};
}

/// 按拾取侧和距离计算偏移后的实体几何。
/// @param e 供计算的源实体副本。
/// @param op 偏移距离及侧点。
EntityInfo offset(EntityInfo e, const OffsetEntity &op)
{
    Curve source(e);
    double d = op.distance;
    if (!std::isfinite(d) || std::abs(d) <= eps || (op.side && d < 0))
        throw std::invalid_argument("指定侧点时偏移距离必须为正，且不能为零");
    if (op.side)
    {
        checkPoint(*op.side);
        // 圆心也是合法的向内偏移侧点，仅在修剪时才需要确定圆周参数。
        const auto &s = source.spans.front().round() ? source.spans.front() : source.spans[source.nearest(*op.side).first];
        const double side =
            s.round() ? length(xy(*op.side) - xy(s.arc.center)) - s.arc.radius : QPointF::dotProduct(normal(s.end - s.start), xy(*op.side) - s.start);
        if (std::abs(side) < eps)
            throw std::invalid_argument("请指定偏移方向");
        d = std::copysign(d, side);
    }
    if (auto c = std::get_if<Circle>(&e.geometry))
        c->radius += d;
    else if (auto a = std::get_if<Arc>(&e.geometry))
        a->radius += d;
    else
    {
        auto moved = source.spans;
        for (auto &s : moved)
        {
            const auto delta = d * normal(s.end - s.start);
            s.start += delta;
            s.end += delta;
        }
        for (size_t i = source.closed ? 0 : 1; i < moved.size(); ++i)
        {
            auto &prev = moved[(i + moved.size() - 1) % moved.size()], &next = moved[i];
            auto points = intersections(prev, next);
            if (!points.empty())
                prev.end = next.start = points.front();
            else if (length(prev.end - next.start) > eps)
                throw std::invalid_argument("折返线无法偏移");
        }
        std::vector<Point3d> points;
        for (size_t i = 0; i < moved.size(); ++i)
        {
            const auto &s = moved[i], &old = source.spans[i];
            if (QPointF::dotProduct(s.end - s.start, old.end - old.start) <= 0)
                throw std::invalid_argument("偏移距离超出可用范围");
            points.push_back(point(s.start));
        }
        if (!source.closed)
            points.push_back(point(moved.back().end));
        if (auto line = std::get_if<Line>(&e.geometry))
            *line = {points.front(), points.back()};
        else
            e.geometry = Polyline{points, source.closed};
    }
    validate(e);
    return e;
}
} // namespace

/// 求偏移结果或修剪后的保留段，不分配句柄。
/// @param change 偏移或修剪请求。
std::vector<EntityInfo> Model::curves(const Edit &change) const
{
    if (auto op = std::get_if<OffsetEntity>(&change))
        return {offset(get(op->handle), *op)};
    auto trim = std::get_if<TrimEntity>(&change);
    if (!trim)
        throw std::invalid_argument("请选择偏移或修剪命令");
    auto e = get(trim->handle);
    Curve source(e);
    const double end = static_cast<double>(source.spans.size());
    auto [index, fraction] = source.nearest(trim->pick);
    const double pick = index + fraction;
    std::vector<double> cuts;
    for (auto id : trim->cutters)
    {
        if (id == trim->handle)
            throw std::invalid_argument("不能使用自身修剪");
        Curve cutter(get(id, false));
        for (size_t i = 0; i < source.spans.size(); ++i)
        {
            const auto &a = source.spans[i];
            for (const auto &b : cutter.spans)
                for (auto p : intersections(a, b))
                {
                    const double u = a.param(p), v = b.param(p);
                    if (u < -eps || v < -eps || u > 1 + eps || v > 1 + eps)
                        continue;
                    double t = i + std::clamp(u, 0.0, 1.0);
                    if (t >= end - eps && source.closed)
                        t = 0;
                    if (!source.closed && (t <= eps || t >= end - eps))
                        continue;
                    if (std::abs(t - pick) <= eps || (source.closed && std::abs(std::abs(t - pick) - end) <= eps))
                        throw std::invalid_argument("请避开交点选择要移除的区段");
                    cuts.push_back(t);
                }
        }
    }
    std::sort(cuts.begin(), cuts.end());
    // 合并因数值误差近似重合的裁剪参数。
    // 参数 a 为第一个裁剪参数，b 为第二个裁剪参数。
    cuts.erase(std::unique(cuts.begin(), cuts.end(), [](double a, double b) { return std::abs(a - b) < eps; }), cuts.end());
    if (cuts.size() < (source.closed ? 2u : 1u))
        throw std::invalid_argument("没有足够的有效交点");
    std::vector<EntityInfo> result;
    // 复制原实体属性，从指定参数区间生成一段保留几何。
    // 参数 a 为保留区间的起点参数，b 为保留区间的终点参数。
    auto keep = [&](double a, double b)
    {
        EntityInfo piece = e;
        if (source.spans.front().round())
        {
            auto arc = source.spans.front().arc;
            arc.start = positiveAngle(arc.start + a * arc.sweep);
            arc.sweep *= b - a;
            piece.geometry = arc;
        }
        else if (std::holds_alternative<Line>(e.geometry))
            piece.geometry = Line{point(source.at(a)), point(source.at(b))};
        else
        {
            Polyline path;
            path.points.push_back(point(source.at(a)));
            for (double t = std::floor(a + eps) + 1; t < b - eps; ++t)
                path.points.push_back(point(source.at(t)));
            path.points.push_back(point(source.at(b)));
            piece.geometry = std::move(path);
        }
        validate(piece);
        result.push_back(std::move(piece));
    };
    // 删除拾取点所在的参数区间。闭合曲线的保留段可以跨过参数起点。
    auto it = std::upper_bound(cuts.begin(), cuts.end(), pick);
    if (source.closed)
    {
        double a = it == cuts.end() ? cuts.front() : *it, b = it == cuts.begin() ? cuts.back() : *std::prev(it);
        keep(a, b < a ? b + end : b);
    }
    else
    {
        if (it != cuts.begin())
            keep(0, *std::prev(it));
        if (it != cuts.end())
            keep(*it, end);
    }
    return result;
}
} // namespace agentcad::occt
