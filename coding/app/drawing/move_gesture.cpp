#include "drawing/move_gesture.h"
#include <QApplication>
#include <cmath>

namespace agentcad
{
namespace
{
struct Arrow
{
    Vector3d axis;
    const char *label;
    QColor color;
    QPointF unit;
    bool hovered;
};

struct Handles
{
    QPointF center;
    std::vector<Arrow> arrows;
};

// 轴柄尺寸固定在逻辑像素空间。绘制和拾取共享一个计算结果，防止高 DPI 下箭头与热区分离。
/// 按屏幕投影计算当前选集的三维轴柄位置与命中状态。
/// @param session 包含选集的当前会话。
/// @param view 当前相机视口。
/// @param ratio 设备像素比。
/// @param cursor 鼠标逻辑像素位置。
Handles handles(const Session &session, const occt::Viewport &view, double ratio, QPoint cursor)
{
    std::optional<Bounds3d> bounds;
    for (auto id : session.selection())
    {
        const auto &entity = session.model().entities.at(id);
        const auto *body = std::get_if<SolidInfo>(&entity.geometry);
        if (!body || !body->extents || session.model().layers.at(entity.layer).locked)
            return {};
        if (bounds)
            bounds->include(*body->extents);
        else
            bounds = *body->extents;
    }
    if (!bounds)
        return {};
    Handles result;
    result.center = view.project(bounds->center()) / ratio;
    const auto offset = cursor - result.center;
    const double scale = view.framing().scale;
    // 投影移动轴并计算指针是否命中其箭头。
    // 参数 axis 为模型空间轴向量，name 为轴标签，color 为箭头颜色。
    auto append = [&](Vector3d axis, const char *name, QColor color)
    {
        auto v = view.projectVector(axis) / scale;
        const auto length = std::hypot(v.x(), v.y());
        // 近乎正对观察者的轴缺少足够屏幕分量，强行反算会把微小抖动放大成巨大位移。
        if (length < .16)
            return;
        v /= length;
        const double along = QPointF::dotProduct(offset, v);
        const double across = std::abs(offset.x() * v.y() - offset.y() * v.x());
        result.arrows.push_back({axis, name, color, v, along >= 13 && along <= 81 && across <= 7});
    };
    append({1, 0, 0}, "X", "#ff827c");
    append({0, 1, 0}, "Y", "#79ef99");
    append({0, 0, 1}, "Z", "#71bcff");
    return result;
}

} // namespace

/// 捕获移动手势开始时的图纸状态和相机参数。
/// @param session 手势开始时的会话。
/// @param view 用于换算位移的相机视口。
/// @param start 按下时的逻辑像素位置。
/// @param ratio 设备像素比。
MoveGesture::MoveGesture(const Session &session, const occt::Viewport &view, QPoint start, double ratio)
    : start_(start), ratio_(ratio), revision_(session.revision()), frame_(view.framing()), selection_(session.selection())
{
}

/// 根据可移动选集、几何类型和拾取位置创建移动手势。
/// @param session 当前会话。
/// @param view 当前相机视口。
/// @param spatial 是否为三维模式。
/// @param start 按下时的逻辑像素位置。
/// @param ratio 设备像素比。
std::optional<MoveGesture> MoveGesture::begin(const Session &session, const occt::Viewport &view, bool spatial, QPoint start, double ratio)
{
    if (session.busy() || (!spatial && session.selection().empty()))
        return {};
    MoveGesture drag(session, view, start, ratio);
    if (spatial)
    {
        for (const auto &arrow : handles(session, view, ratio, start).arrows)
            if (arrow.hovered)
            {
                drag.axis_ = arrow.axis;
                drag.targets_ = drag.selection_;
                return drag;
            }
    }

    drag.hit_ = view.pick(start * ratio, qRound(4 * ratio));
    if (!drag.hit_)
        return {};
    const auto hit = *drag.hit_;
    if (drag.selection_.count(hit))
        drag.targets_ = drag.selection_;
    else if (spatial)
        drag.targets_.insert(hit);
    else
        return {};
    // 三维中的草图仍在世界 XY 平面，不能套用相机平移。混合选集保留框选行为。
    for (auto id : drag.targets_)
    {
        const auto &entity = session.model().entities.at(id);
        drag.locked_ |= session.model().layers.at(entity.layer).locked;
        if (spatial ? !std::holds_alternative<SolidInfo>(entity.geometry) : !entity.planar())
            return {};
    }
    return drag;
}

/// 以逻辑像素绘制可用于实体移动的世界轴柄。
/// @param p 画布绘制器。
/// @param session 提供选集的会话。
/// @param view 当前相机视口。
/// @param ratio 设备像素比。
/// @param cursor 鼠标逻辑像素位置。
void MoveGesture::paintHandles(QPainter &p, const Session &session, const occt::Viewport &view, double ratio, QPoint cursor)
{
    const auto gizmo = handles(session, view, ratio, cursor);
    if (gizmo.arrows.empty())
        return;
    p.save();
    const QPointF center = gizmo.center;
    for (const auto &arrow : gizmo.arrows)
    {
        const auto v = arrow.unit;
        const auto normal = QPointF(-v.y(), v.x());
        const auto color = arrow.hovered ? QColor("#ffe087") : arrow.color;
        const auto base = center + v * 52;
        const QPolygonF head({base + normal * 5, base - normal * 5, center + v * 65});
        p.setPen(QPen(QColor("#13202e"), 5, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(center, base);
        p.setPen(QPen(color, arrow.hovered ? 4 : 2.5, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(center, base);
        p.setBrush(color);
        p.setPen(QPen(QColor("#13202e"), 1));
        p.drawPolygon(head);
        auto badge = center + v * 76;
        p.setBrush(QColor("#16293c"));
        p.drawEllipse(badge, 10, 10);
        p.setPen(color);
        p.drawText(QRectF(badge - QPointF(10, 10), QSizeF(20, 20)), Qt::AlignCenter, arrow.label);
    }
    p.setBrush(QColor("#eef8ff"));
    p.setPen(QPen(QColor("#13202e"), 2));
    p.drawEllipse(center, 5, 5);
    p.restore();
}

/// 按当前手势计算世界位移，供画布预览。
/// @param view 用于屏幕与世界坐标换算的视口。
/// @param cursor 鼠标逻辑像素位置。
void MoveGesture::update(const occt::Viewport &view, QPoint cursor)
{
    const auto distance = cursor - start_;
    if (!moving_)
    {
        if (distance.manhattanLength() < QApplication::startDragDistance())
            return;
        if (locked_)
            throw std::invalid_argument("选集中有锁定图层的对象，请先解锁再移动");
        moving_ = true;
        for (auto id : targets_)
            ghost_.addPath(view.outline(id));
    }
    const QPointF pixels = QPointF(distance) * ratio_;
    if (axis_)
    {
        // 将拖动向量投到世界单位轴的屏幕投影上，得到沿该轴的有符号模型距离。
        const auto projected = view.projectVector(*axis_);
        const auto amount = QPointF::dotProduct(pixels, projected) / QPointF::dotProduct(projected, projected);
        delta_ = {amount * axis_->x, amount * axis_->y, amount * axis_->z};
    }
    else
        delta_ = view.screenDisplacement(pixels);
    validateDisplacement(delta_);
}

/// 绘制当前对象移动的临时轮廓和位移提示。
/// @param p 画布绘制器。
/// @param view 用于投影几何的视口。
/// @param cursor 鼠标逻辑像素位置。
void MoveGesture::paint(QPainter &p, const occt::Viewport &view, QPoint cursor) const
{
    if (!moving_)
        return;
    p.save();
    const auto offset = view.projectVector(delta_) / ratio_;
    p.setPen(QPen(QColor("#9bd3e8"), 1, Qt::DashLine));
    p.drawLine(QPointF(start_), start_ + offset);
    p.save();
    p.translate(offset);
    p.scale(1 / ratio_, 1 / ratio_);
    p.setPen(QPen(QColor("#76ffbd"), 2 * ratio_));
    p.setBrush(Qt::NoBrush);
    p.drawPath(ghost_);
    p.restore();
    auto text = QString("ΔX %1    ΔY %2    ΔZ %3").arg(delta_.x, 0, 'g', 6).arg(delta_.y, 0, 'g', 6).arg(delta_.z, 0, 'g', 6);
    auto label = p.fontMetrics().boundingRect(text).adjusted(-9, -5, 9, 5);
    label.moveTopLeft(cursor + QPoint(15, 18));
    if (label.right() > p.viewport().right() - 4)
        label.moveRight(p.viewport().right() - 4);
    if (label.bottom() > p.viewport().bottom() - 4)
        label.moveBottom(cursor.y() - 14);
    p.setBrush(QColor("#142b37"));
    p.setPen(QColor("#76ffbd"));
    p.drawRoundedRect(label, 5, 5);
    p.drawText(label, Qt::AlignCenter, text);
    p.restore();
}

/// 在释放时校验仍是同一图纸状态，并把有效移动批量提交。
/// @param session 写入编辑的会话。
/// @param view 用于计算最终位移的视口。
/// @param cursor 释放时的逻辑像素位置。
void MoveGesture::finish(Session &session, const occt::Viewport &view, QPoint cursor)
{
    const auto now = view.framing();
    if (session.busy() || revision_ != session.revision() || selection_ != session.selection() || now.scale != frame_.scale ||
        now.target.x != frame_.target.x || now.target.y != frame_.target.y || now.target.z != frame_.target.z)
        throw std::runtime_error("文档、选集或视图已变化，移动已取消");
    update(view, cursor);
    if (!moving_)
    {
        if (hit_)
            session.select({*hit_}, false, false);
        return;
    }
    if (std::hypot(delta_.x, delta_.y, delta_.z) <= distanceTolerance)
        return;
    std::vector<Edit> edits;
    for (auto id : targets_)
        edits.push_back(MoveEntity{id, delta_});
    // 由 Session 对整组选集只提交一次。任一图层被锁定时，内核回滚全部实体。
    session.apply(edits);
    session.select({targets_.begin(), targets_.end()}, false, false);
}
} // namespace agentcad
