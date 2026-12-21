#include "drawing/canvas.h"
#include "ui/view_cube.h"
#include <QApplication>
#include <QFocusEvent>
#include <QMouseEvent>
#include <QWheelEvent>
#include <cmath>

namespace agentcad
{
/// 失去焦点时取消未完成手势，并交回 Qt 的默认处理。
/// @param event Qt 焦点事件。
void Canvas::focusOutEvent(QFocusEvent *event)
{
    cancelGesture();
    QWidget::focusOutEvent(event);
}

/// 按拾取结果处理实体属性编辑或二维图元的双击操作。
/// @param e 包含点击位置和按键状态的鼠标事件。
void Canvas::mouseDoubleClickEvent(QMouseEvent *e)
{
    if (!orbit_ && !move_ && !pan_ && spatial_ && !drawingTool() && ready() && e->button() == Qt::LeftButton && !e->modifiers() &&
        ui::ViewCube(size(), angles_).commandAt(e->localPos()).isEmpty())
    {
        try
        {
            const auto ratio = devicePixelRatioF();
            const auto id = view.pick(e->pos() * ratio, qRound(4 * ratio));
            if (id && std::holds_alternative<SolidInfo>(session.model().entities.at(*id).geometry))
            {
                session.select({*id}, false, false);
                if (changed)
                    changed();
                execute("EDIT3D");
                return;
            }
        }
        catch (const std::exception &error)
        {
            report(error);
            return;
        }
    }
    QWidget::mouseDoubleClickEvent(e);
}

/// 在按下时选择当前手势，或为绘图工具接收一个点。
/// @param e 包含按键、位置与修饰键的鼠标事件。
void Canvas::mousePressEvent(QMouseEvent *e)
{
    cursor_ = e->pos();
    if (e->button() == Qt::RightButton)
    {
        activate(Tool::Select);
        return;
    }
    if (!ready() || orbit_ || pan_ || box_ || move_)
        return;
    const bool middle = e->button() == Qt::MiddleButton;
    const bool left = e->button() == Qt::LeftButton;
    if (!drawingTool() && ((middle && e->modifiers().testFlag(Qt::ShiftModifier)) || (left && e->modifiers().testFlag(Qt::AltModifier))))
    {
        orbit_ = Orbit{e->button(), cursor_, angles_, {}};
        return;
    }
    if (middle)
    {
        clearCurvePreview();
        pan_ = cursor_;
        setCursor(Qt::ClosedHandCursor);
        return;
    }
    if (!left)
        return;
    if (!drawingTool())
    {
        if (showViewCube() && !e->modifiers())
        {
            const auto face = ui::ViewCube(size(), angles_).commandAt(e->localPos());
            if (!face.isEmpty())
            {
                orbit_ = Orbit{Qt::LeftButton, cursor_, angles_, face};
                return;
            }
        }
        // 先尝试开启移动手势。没有可拖动目标，或按住修饰键时，进入选择手势。
        try
        {
            if (!e->modifiers())
                move_ = MoveGesture::begin(session, view, spatial_, cursor_, devicePixelRatioF());
            if (!move_)
                box_ = cursor_;
        }
        catch (const std::exception &error)
        {
            report(error);
        }
        return;
    }
    try
    {
        // 先把光标换算为应用了捕捉和正交的模型坐标，再交给工具推进绘图步骤。
        acceptPoint(pickPoint(e->localPos()));
    }
    catch (const std::exception &error)
    {
        report(error);
    }
}

/// 在移动时更新正在进行的手势、捕捉信息和临时画面。
/// @param e 包含鼠标当前位置的事件。
void Canvas::mouseMoveEvent(QMouseEvent *e)
{
    const auto area = ui::ViewCube::area(size());
    if (showViewCube() && (area.contains(cursor_) || area.contains(e->pos())))
        update(area);
    cursor_ = e->pos();
    if (!ready())
        return;
    try
    {
        const auto ratio = devicePixelRatioF();
        if (orbit_)
        {
            updateOrbit(cursor_);
            return;
        }
        if (move_)
        {
            move_->update(view, cursor_);
            if (move_->moving())
                setCursor(Qt::SizeAllCursor);
            update();
            return;
        }
        if (pan_)
        {
            const auto delta = cursor_ - *pan_;
            pan_ = cursor_;
            view.pan(QPointF(delta) * ratio);
            refresh();
            return;
        }
        if (spatial_)
        {
            if (coordinates)
                coordinates("Alt + 左键旋转视角    中键平移    滚轮缩放");
            if (box_ || !session.selection().empty())
                update();
            return;
        }
        const auto pos = pickPoint(e->localPos());
        preview_ = pos;
        if ((tool_ == Tool::Trim || tool_ == Tool::Extend || filletFirst_ || offset_) && !pan_ && !previewTimer_.isActive())
            previewTimer_.start();
        if (coordinates)
        {
            auto label = QString("X  %1     Y  %2").arg(pos.x, 0, 'f', 3).arg(pos.y, 0, 'f', 3);
            if (hit_)
                label += "    " + snapLabel(hit_->kind);
            if (!points_.empty())
            {
                const auto base = points_.back();
                const auto dx = pos.x - base.x, dy = pos.y - base.y;
                if (tool_ == Tool::Rotate)
                    label += QString("    角度  %1°").arg(std::atan2(dy, dx) * 180 / pi, 0, 'f', 2);
                else if (tool_ == Tool::Rectangle)
                    label += QString("    %1 × %2").arg(std::abs(dx), 0, 'f', 2).arg(std::abs(dy), 0, 'f', 2);
                else
                    label += QString(tool_ == Tool::Circle ? "    半径  %1" : "    长度  %1").arg(std::hypot(dx, dy), 0, 'f', 3);
            }
            coordinates(label);
        }
        if (box_ || drawingTool())
            update();
    }
    catch (const std::exception &error)
    {
        cancelGesture();
        report(error);
    }
}

/// 在释放时完成环绕、对象移动或框选。
/// @param e 包含释放按键、位置和修饰键的鼠标事件。
void Canvas::mouseReleaseEvent(QMouseEvent *e)
{
    if (orbit_ && orbit_->button == e->button())
    {
        try
        {
            updateOrbit(e->pos());
            const auto gesture = *orbit_;
            orbit_.reset();
            setCursor(Qt::CrossCursor);
            if (gesture.moved)
                refresh();
            else if (!gesture.face.isEmpty() && gesture.face == ui::ViewCube(size(), angles_).commandAt(e->localPos()))
                execute(gesture.face);
        }
        catch (const std::exception &error)
        {
            cancelGesture();
            report(error);
        }
        return;
    }
    if (e->button() == Qt::MiddleButton)
    {
        pan_.reset();
        setCursor(Qt::CrossCursor);
        return;
    }
    if (e->button() == Qt::LeftButton && move_)
    {
        // 清除手势后再通知属性面板，避免联动刷新再次进入同一手势。
        auto gesture = std::move(*move_);
        move_.reset();
        setCursor(Qt::CrossCursor);
        try
        {
            const auto before = session.revision();
            // 释放点用于最后一次位移计算。修订变化表示本次操作确实提交了几何。
            gesture.finish(session, view, e->pos());
            if (before != session.revision())
                refresh();
            if (changed)
                changed();
        }
        catch (const std::exception &error)
        {
            report(error);
        }
        update();
        return;
    }
    if (e->button() != Qt::LeftButton || !box_)
        return;
    auto a = *box_;
    auto b = e->pos();
    box_.reset();
    const auto click = (a - b).manhattanLength() <= 4;
    // 从右向左框选可选中相交对象，从左向右要求对象完全落在框内。点击使用小范围相交拾取。
    const auto crossing = click || b.x() < a.x();
    if (click)
    {
        a = b - QPoint(4, 4);
        b += QPoint(4, 4);
    }
    try
    {
        const auto ratio = devicePixelRatioF();
        const auto face = click ? view.surfaceAt(e->pos() * ratio) : std::nullopt;
        const auto ids = face ? std::vector<Handle>{*face} : view.select(a * ratio, b * ratio, crossing);
        session.select(ids, e->modifiers().testFlag(Qt::ShiftModifier), e->modifiers().testFlag(Qt::ControlModifier));
        if (changed)
            changed();
    }
    catch (const std::exception &error)
    {
        report(error);
    }
    update();
}

/// 用滚轮在光标位置缩放视图。
/// @param e 提供滚动量和锚点位置的事件。
void Canvas::wheelEvent(QWheelEvent *e)
{
    if (!ready() || orbit_ || pan_ || box_ || move_)
        return;
    try
    {
        view.zoomAt(e->position() * devicePixelRatioF(), std::pow(1.2, e->angleDelta().y() / 120.0));
        refresh();
    }
    catch (const std::exception &error)
    {
        report(error);
    }
}

} // namespace agentcad
