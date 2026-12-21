#include "drawing/canvas.h"
#include <agentcad/commands/drafting.h>
#include <algorithm>
#include <cmath>

namespace agentcad
{
Point3d Canvas::pickPoint(QPointF pixel)
{
    hit_.reset();
    const auto ratio = devicePixelRatioF();
    const auto pos = view.onPlane(pixel * ratio);
    // 侧点和修剪点表达用户点击的区域，吸到边界上反而丢失方向。
    if (!drawingTool() || tool_ == Tool::Offset || tool_ == Tool::Trim || tool_ == Tool::Extend || tool_ == Tool::Fillet ||
        tool_ == Tool::DimRadius || tool_ == Tool::DimDiameter || pan_)
        return pos;
    std::optional<Point3d> base;
    if (!points_.empty())
        base = points_.back();
    if (snapping_)
    {
        // 索引按模型坐标保存。缩放、平移和切换 DPI 时仅需更新公差。
        if (!snapIndex_ || snapRevision_ != session.revision())
        {
            snapIndex_.emplace(session.model());
            snapRevision_ = session.revision();
        }
        const auto tolerance = snapTolerance(view, pixel, ratio);
        hit_ = snapIndex_->nearest(pos, tolerance, base);
        if (tool_ == Tool::Polyline && points_.size() >= 3)
        {
            // 未提交的首点还不在数据库内，允许鼠标捕捉首点直接闭合。
            auto distance = [&](Point3d p) { return std::hypot(p.x - pos.x, p.y - pos.y); };
            const auto first = distance(points_.front());
            if (first <= tolerance && (!hit_ || first <= distance(hit_->point)))
                hit_ = SnapHit{points_.front(), SnapKind::Endpoint};
        }
        if (hit_)
            return hit_->point;
    }
    if (ortho_ && base && tool_ != Tool::Rectangle && tool_ != Tool::Arc && tool_ != Tool::DimHorizontal && tool_ != Tool::DimVertical &&
        tool_ != Tool::DimAligned)
        return orthogonal(*base, pos);
    return pos;
}

void Canvas::finishEdit()
{
    activate(Tool::Select);
    if (changed)
        changed();
    refresh();
}

void Canvas::finishPolyline(bool closed)
{
    session.apply({AddPolyline{Polyline{points_, closed}, session.layer()}});
    finishEdit();
}

void Canvas::clearCurvePreview()
{
    previewTimer_.stop();
    trimTarget_.reset();
    resultPreview_.clear();
}

void Canvas::updateCurvePreview()
{
    clearCurvePreview();
    if (preview_ && !pan_ && (tool_ == Tool::Extend || (tool_ == Tool::Fillet && filletFirst_)))
    {
        try
        {
            for (const auto &op : lineEdits(*preview_))
            {
                EntityInfo item;
                if (auto *v = std::get_if<SetGeometry>(&op))
                    item.geometry = std::get<Line>(v->geometry);
                else if (auto *arc = std::get_if<AddArc>(&op))
                    item.geometry = arc->arc;
                resultPreview_.push_back(std::move(item));
            }
        }
        catch (const std::exception &)
        {
            clearCurvePreview();
        }
        update();
        return;
    }
    if (!previewCurve || !preview_ || pan_ || (tool_ != Tool::Offset && tool_ != Tool::Trim))
        return;
    try
    {
        const auto op = curveAt(*preview_);
        resultPreview_ = previewCurve(op);
        if (auto *trim = std::get_if<TrimEntity>(&op))
            trimTarget_ = trim->handle;
    }
    catch (const std::exception &)
    {
        // 悬停可能落在空白区或交点上。点击时重新求值并显示失败原因，避免刷屏。
        clearCurvePreview();
    }
    update();
}

Edit Canvas::curveAt(Point3d point)
{
    const auto &boundaries = session.selection();
    if (tool_ == Tool::Offset)
    {
        if (!offset_ || boundaries.size() != 1)
            throw std::invalid_argument("请选择一条曲线并先输入正的偏移距离");
        return OffsetEntity{*boundaries.begin(), *offset_, point};
    }
    const auto pixel = view.project(point);
    const auto radius = QPointF(4, 4) * devicePixelRatioF();
    std::optional<Handle> target;
    for (auto id : view.select((pixel - radius).toPoint(), (pixel + radius).toPoint(), true))
    {
        if (boundaries.count(id) || !session.model().visible(id) || target == id)
            continue;
        if (target)
            throw std::invalid_argument("拾取范围内有多个目标，请放大后再点选区段");
        target = id;
    }
    if (!target)
        throw std::invalid_argument("请点选边界以外的目标曲线");
    return TrimEntity{*target, {boundaries.begin(), boundaries.end()}, point};
}

Handle Canvas::pickLine(Point3d point, bool skipBoundaries)
{
    const auto p = view.project(point);
    const auto r = QPointF(4, 4) * devicePixelRatioF();
    std::optional<Handle> target;
    for (auto id : view.select((p - r).toPoint(), (p + r).toPoint(), true))
    {
        if ((skipBoundaries && session.selection().count(id)) || !session.model().visible(id) ||
            !std::holds_alternative<Line>(session.model().entities.at(id).geometry))
            continue;
        if (target && *target != id)
            throw std::invalid_argument("附近有多条直线，请放大或远离交点再试");
        target = id;
    }
    if (!target)
        throw std::invalid_argument("请点选目标直线");
    return *target;
}

std::vector<Edit> Canvas::lineEdits(Point3d point)
{
    auto &ids = session.selection();
    if (tool_ == Tool::Extend)
        return drafting::extend(session.model(), pickLine(point, true), {ids.begin(), ids.end()}, point);
    return drafting::fillet(session.model(), filletFirst_.value(), points_.at(0), pickLine(point, false), point, filletRadius_.value());
}

Dimension Canvas::dimensionAt(Point3d point) const
{
    if (tool_ == Tool::DimRadius || tool_ == Tool::DimDiameter)
    {
        if (session.selection().size() != 1)
            throw std::invalid_argument("请重新选择一个圆");
        const auto &circle = std::get<Circle>(session.model().entities.at(*session.selection().begin()).geometry);
        const auto c = circle.center;
        const auto x = point.x - c.x, y = point.y - c.y, d = std::hypot(x, y);
        if (d <= distanceTolerance)
            throw std::invalid_argument("指定圆心以外的位置");
        return {tool_ == Tool::DimRadius ? DimensionKind::Radius : DimensionKind::Diameter,
                c,
                {c.x + x / d * circle.radius, c.y + y / d * circle.radius},
                {},
                0,
                std::max(0.0, d - circle.radius)};
    }
    return {tool_ == Tool::DimAligned ? DimensionKind::Aligned : DimensionKind::Linear, points_.at(0), points_.at(1), point,
            tool_ == Tool::DimVertical ? pi / 2 : 0};
}

void Canvas::acceptPoint(Point3d point, std::optional<double> value)
{
    const auto &ids = session.selection();
    if (tool_ == Tool::Polyline && points_.size() >= 3 && point.x == points_.front().x && point.y == points_.front().y)
    {
        finishPolyline(true);
        return;
    }
    if (tool_ == Tool::Text)
    {
        label_.position = point;
        session.apply({AddText{label_, session.layer()}});
    }
    else if (tool_ == Tool::Block)
        session.apply({DefineBlock{insert_.name, point, {ids.begin(), ids.end()}}});
    else if (tool_ == Tool::Insert)
    {
        insert_.position = point;
        insert_.layer = session.layer();
        session.apply({insert_});
    }
    else if (tool_ == Tool::Polar)
        session.apply(drafting::polar({ids.begin(), ids.end()}, point, polarCount_, polarDegrees_));
    else if (tool_ == Tool::DimRadius || tool_ == Tool::DimDiameter)
        session.apply({AddDimension{dimensionAt(point), session.layer()}});
    else if (tool_ == Tool::Extend || tool_ == Tool::Fillet)
    {
        if (tool_ == Tool::Fillet && !filletFirst_)
        {
            if (!filletRadius_)
                throw std::invalid_argument("请先输入半径");
            filletFirst_ = pickLine(point, false);
            points_.push_back(point);
            prompt();
            update();
            return;
        }
        session.apply(lineEdits(point));
    }
    else if (tool_ == Tool::Trim || tool_ == Tool::Offset)
    {
        clearCurvePreview();
        update();
        session.apply({curveAt(point)});
    }
    else if (points_.empty() || tool_ == Tool::Polyline ||
             ((tool_ == Tool::Arc || tool_ == Tool::DimHorizontal || tool_ == Tool::DimVertical || tool_ == Tool::DimAligned) && points_.size() == 1))
    {
        if (!points_.empty())
            validatePlanar(Line{points_.back(), point});
        points_.push_back(point);
        preview_.reset();
        hit_.reset();
        prompt();
        update();
        return;
    }
    else
    {
        const auto base = points_.front();
        const auto dx = point.x - base.x, dy = point.y - base.y;
        switch (tool_)
        {
        case Tool::Line:
            session.apply({AddLine{{base, point}, session.layer()}});
            break;
        case Tool::Circle:
            session.apply({AddCircle{{base, value.value_or(std::hypot(dx, dy))}, session.layer()}});
            break;
        case Tool::Arc:
            session.apply({AddArc{threePointArc(base, points_[1], point), session.layer()}});
            break;
        case Tool::Rectangle:
            session.apply({AddPolyline{rectangle(base, point), session.layer()}});
            break;
        case Tool::DimHorizontal:
        case Tool::DimVertical:
        case Tool::DimAligned:
            session.apply({AddDimension{dimensionAt(point), session.layer()}});
            break;
        case Tool::Mirror:
            session.apply(drafting::mirror({ids.begin(), ids.end()}, base, point));
            break;
        case Tool::Copy:
        case Tool::Rotate:
        {
            if (!value)
                validatePlanar(Line{base, point});
            const auto angle = value.value_or(std::atan2(dy, dx) * 180 / pi);
            std::vector<Edit> batch;
            for (auto id : ids)
                if (tool_ == Tool::Copy)
                    batch.push_back(CopyEntity{id, {dx, dy, 0}});
                else if (std::remainder(angle, 360.0) != 0)
                    batch.push_back(RotateEntity{id, base, angle});
            session.apply(batch);
            break;
        }
        default:
            throw std::logic_error("当前工具不接受该点");
        }
    }
    finishEdit();
}
} // namespace agentcad
