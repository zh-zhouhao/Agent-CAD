#include "canvas.h"
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>
#include <cmath>

namespace pythonoda
{
Canvas::Canvas(std::unique_ptr<oda::Drawing> drawing, QString name, bool recovered)
    : session(std::move(drawing), recovered), view(session.drawing()), title(std::move(name))
{
    setMinimumSize(250, 180);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setCursor(Qt::CrossCursor);
}

void Canvas::report(const std::exception &error)
{
    if (note)
        note(QString::fromUtf8(error.what()));
}

void Canvas::activate(Tool tool)
{
    start_.reset();
    box_.reset();
    pan_.reset();
    tool_ = tool;
    setFocus();
    if (note)
        note(tool == Tool::Line ? "请选择直线起点" : tool == Tool::Circle ? "请选择圆心" : "选择实体或拖动框选，Shift 加选，Ctrl 移除");
    update();
}

void Canvas::refresh(bool fit)
{
    try
    {
        const auto ratio = devicePixelRatioF();
        view.resize(qRound(width() * ratio), qRound(height() * ratio));
        if (fit && !session.model().entities.empty())
            view.fit();
        frame_ = view.render();
        frame_.setDevicePixelRatio(ratio);
        initial_ = false;
    }
    catch (const std::exception &error)
    {
        frame_ = QImage();
        report(error);
    }
    update();
}

void Canvas::execute(const QString &command)
{
    if (tool_ != Tool::Select || box_)
        activate(Tool::Select);
    if (command.trimmed().compare("ZOOM_EXTENTS", Qt::CaseInsensitive) == 0)
    {
        refresh(true);
        return;
    }
    session.execute(command);
    if (changed)
        changed();
    refresh();
}

void Canvas::resizeEvent(QResizeEvent *)
{
    refresh(initial_);
}

void Canvas::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), QColor("#18212d"));
    if (frame_.isNull())
    {
        p.setPen(Qt::white);
        p.drawText(rect(), Qt::AlignCenter, "视图不可用，请检查命令记录");
        return;
    }
    p.drawImage(QPoint(), frame_);
    p.setRenderHint(QPainter::Antialiasing);
    const auto ratio = devicePixelRatioF();
    auto project = [&](Point3d point) { return view.project(point) / ratio; };
    auto ring = [&](Point3d center, double radius)
    {
        Point3d edge = center;
        edge.x += radius;
        const auto size = QLineF(project(center), project(edge)).length();
        p.drawEllipse(project(center), size, size);
    };
    // 正式几何只来自 ODA。Qt 叠加临时框选和绘制预览，不产生撤销记录。
    try
    {
        p.setPen(QPen(QColor("#48d8f2"), 2));
        for (auto handle : session.selection())
        {
            const auto &geometry = session.model().entities.at(handle).geometry;
            if (const auto *line = std::get_if<Line>(&geometry))
                p.drawLine(project(line->start), project(line->end));
            if (const auto *circle = std::get_if<Circle>(&geometry); circle && circle->normal.z == 1)
                ring(circle->center, circle->radius);
        }
        if (start_)
        {
            p.setPen(QPen(QColor("#60d8ed"), 1.3, Qt::DashLine));
            p.drawLine(project(*start_), QPointF(cursor_));
            if (tool_ == Tool::Circle)
            {
                const auto end = view.onPlane(QPointF(cursor_) * ratio);
                ring(*start_, std::hypot(end.x - start_->x, end.y - start_->y));
            }
        }
    }
    catch (const std::exception &e)
    {
        report(e);
    }
    if (box_)
    {
        const auto crossing = cursor_.x() < box_->x();
        QColor color(crossing ? "#52d6a4" : "#56b0fa");
        p.setPen(QPen(color, 1, crossing ? Qt::DashLine : Qt::SolidLine));
        color.setAlpha(36);
        p.setBrush(color);
        p.drawRect(QRect(*box_, cursor_).normalized());
    }
}

void Canvas::mousePressEvent(QMouseEvent *e)
{
    cursor_ = e->pos();
    if (e->button() == Qt::MiddleButton)
    {
        pan_ = cursor_;
        return;
    }
    if (e->button() == Qt::RightButton)
    {
        activate(Tool::Select);
        return;
    }
    if (e->button() != Qt::LeftButton || !ready())
        return;
    if (tool_ == Tool::Select)
    {
        box_ = cursor_;
        return;
    }
    try
    {
        const auto point = view.onPlane(e->localPos() * devicePixelRatioF());
        if (!start_)
        {
            start_ = point;
            if (note)
                note(tool_ == Tool::Line ? "请选择直线终点" : "请选择圆周上的点");
            return;
        }
        if (tool_ == Tool::Line)
            session.apply({oda::AddLine{{*start_, point}, session.layer()}});
        else
            session.apply({oda::AddCircle{{*start_, std::hypot(point.x - start_->x, point.y - start_->y)}, session.layer()}});
        activate(Tool::Select);
        if (changed)
            changed();
        refresh();
    }
    catch (const std::exception &error)
    {
        report(error);
    }
}

void Canvas::mouseMoveEvent(QMouseEvent *e)
{
    cursor_ = e->pos();
    if (!ready())
        return;
    try
    {
        const auto ratio = devicePixelRatioF();
        if (pan_)
        {
            view.pan(QPointF(cursor_ - *pan_) * ratio);
            pan_ = cursor_;
            refresh();
        }
        if (coordinates)
        {
            const auto pos = view.onPlane(e->localPos() * ratio);
            coordinates(QString("X  %1     Y  %2").arg(pos.x, 0, 'f', 3).arg(pos.y, 0, 'f', 3));
        }
        if (box_ || start_)
            update();
    }
    catch (const std::exception &error)
    {
        report(error);
    }
}

void Canvas::mouseReleaseEvent(QMouseEvent *e)
{
    if (e->button() == Qt::MiddleButton)
        pan_.reset();
    if (e->button() != Qt::LeftButton || !box_)
        return;
    auto a = *box_;
    auto b = e->pos();
    box_.reset();
    const auto click = (a - b).manhattanLength() <= 4;
    const auto crossing = click || b.x() < a.x();
    if (click)
    {
        a = b - QPoint(4, 4);
        b += QPoint(4, 4);
    }
    try
    {
        const auto ratio = devicePixelRatioF();
        const auto ids = view.select(a * ratio, b * ratio, crossing);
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

void Canvas::wheelEvent(QWheelEvent *e)
{
    if (!ready())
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

void Canvas::keyPressEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Escape)
    {
        if (tool_ == Tool::Select && !box_)
            session.select({}, false, false);
        activate(Tool::Select);
        if (changed)
            changed();
        return;
    }
    QWidget::keyPressEvent(e);
}
} // namespace pythonoda
