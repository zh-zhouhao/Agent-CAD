#include "canvas.h"
#include "ui/drafting_guides.h"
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
    cancelPreview();
    tool_ = tool;
    if (toolChanged)
        toolChanged();
    setFocus();
    if (note)
        note(tool == Tool::Line     ? "请选择直线起点或输入 x,y"
             : tool == Tool::Circle ? "请选择圆心或输入 x,y"
                                    : "选择实体或拖动框选，Shift 加选，Ctrl 移除");
    update();
}

void Canvas::setSnapping(bool enabled)
{
    snapping_ = enabled;
    hit_.reset();
    update();
}

void Canvas::cancelPreview()
{
    start_.reset();
    hit_.reset();
    box_.reset();
    pan_.reset();
    const bool notify = drawingTool();
    tool_ = Tool::Select;
    if (notify && toolChanged)
        toolChanged();
    update();
}

void Canvas::hideEvent(QHideEvent *event)
{
    cancelPreview();
    QWidget::hideEvent(event);
}

void Canvas::leaveEvent(QEvent *event)
{
    hit_.reset();
    update();
    QWidget::leaveEvent(event);
}

Point3d Canvas::pickPoint(QPointF pixel)
{
    hit_.reset();
    const auto ratio = devicePixelRatioF();
    if (snapping_ && drawingTool() && !pan_)
    {
        if (!snapIndex_)
            snapIndex_.emplace(session.model(), view, ratio, rect());
        hit_ = snapIndex_->nearest(pixel);
        if (hit_)
            return hit_->point;
    }
    return view.onPlane(pixel * ratio);
}

void Canvas::acceptPoint(Point3d point, std::optional<double> radius)
{
    if (!start_)
    {
        start_ = point;
        if (note)
            note(tool_ == Tool::Line ? "请选择终点或输入 x,y" : "请选择圆周点或输入半径");
        update();
        return;
    }
    if (tool_ == Tool::Line)
        session.apply({oda::AddLine{{*start_, point}, session.layer()}});
    else
        session.apply({oda::AddCircle{{*start_, radius.value_or(std::hypot(point.x - start_->x, point.y - start_->y))}, session.layer()}});
    activate(Tool::Select);
    if (changed)
        changed();
    refresh();
}

void Canvas::refresh(bool fit)
{
    snapIndex_.reset();
    hit_.reset();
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
    const auto text = command.trimmed();
    if (text.compare("LINE", Qt::CaseInsensitive) == 0 || text.compare("CIRCLE", Qt::CaseInsensitive) == 0)
    {
        activate(text.compare("LINE", Qt::CaseInsensitive) == 0 ? Tool::Line : Tool::Circle);
        return;
    }
    // 键盘坐标不参与捕捉。鼠标和键盘最终提交完全相同的绘制事务。
    if (drawingTool() && !text.isEmpty() && (text.at(0).isDigit() || QString("+-.,").contains(text.at(0))))
    {
        if (tool_ == Tool::Circle && start_ && !text.contains(','))
            acceptPoint(*start_, input::number(text));
        else
            acceptPoint(input::point(text));
        return;
    }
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
        if (guides_)
            ui::paintDraftingGuides(p, size(), project({0, 0, 0}), project({1, 0, 0}), project({0, 1, 0}));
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
            p.drawLine(project(*start_), hit_ ? hit_->pixel : QPointF(cursor_));
            if (tool_ == Tool::Circle)
            {
                const auto end = hit_ ? hit_->point : view.onPlane(QPointF(cursor_) * ratio);
                ring(*start_, std::hypot(end.x - start_->x, end.y - start_->y));
            }
        }
        if (hit_)
        {
            const auto pos = hit_->pixel;
            p.setPen(QPen(QColor("#ffcd58"), 2));
            if (hit_->center)
                p.drawEllipse(pos, 6, 6);
            else
                p.drawRect(QRectF(pos - QPointF(5, 5), QSizeF(10, 10)));
            p.drawText(pos + QPointF(10, -10), hit_->center ? "圆心" : "端点");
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
        acceptPoint(pickPoint(e->localPos()));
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
        const auto pos = pickPoint(e->localPos());
        if (coordinates)
        {
            auto label = QString("X  %1     Y  %2").arg(pos.x, 0, 'f', 3).arg(pos.y, 0, 'f', 3);
            if (hit_)
                label += hit_->center ? "    圆心" : "    端点";
            if (start_)
                label +=
                    QString(tool_ == Tool::Line ? "    长度  %1" : "    半径  %1").arg(std::hypot(pos.x - start_->x, pos.y - start_->y), 0, 'f', 3);
            coordinates(label);
        }
        if (box_ || drawingTool())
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
    if (e->key() == Qt::Key_Delete && !drawingTool())
    {
        try
        {
            execute("ERASE");
        }
        catch (const std::exception &error)
        {
            report(error);
        }
        return;
    }
    if (typeCommand && !e->text().isEmpty() && e->text().at(0).isPrint() && !(e->modifiers() & (Qt::ControlModifier | Qt::AltModifier)))
    {
        typeCommand(e->text());
        return;
    }
    QWidget::keyPressEvent(e);
}
} // namespace pythonoda
