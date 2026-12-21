#include "drawing/canvas.h"
#include "ui/view_bar.h"
#include <algorithm>
#include <cmath>

namespace agentcad
{
Canvas::Canvas(std::unique_ptr<occt::Document> drawing, QString name, bool recovered)
    : session(std::move(drawing), recovered), view(session.document()), title(std::move(name))
{
    // 新图保持俯视。含三维实体的图纸默认从等轴测方向观察。
    for (const auto &[id, item] : session.model().entities)
        if (std::holds_alternative<SolidInfo>(item.geometry) && session.model().visible(id))
        {
            spatial_ = true;
            angles_ = ViewAngles::isometric();
            // 旋转和点选默认使用带深度的实体表面。二维工具仍会切换到俯视线框。
            hidden_ = shaded_ = true;
            view.setShaded(true);
            break;
        }
    viewBar_ = new ui::ViewBar(this,
                               [this](const QString &command)
                               {
                                   try
                                   {
                                       execute(command);
                                       setFocus();
                                   }
                                   catch (const std::exception &error)
                                   {
                                       report(error);
                                       syncViewBar();
                                   }
                               });
    syncViewBar();
    setMinimumSize(250, 180);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setCursor(Qt::CrossCursor);
    // 合并高频的鼠标事件。曲线协议和绘图数据库只能在 UI 线程调用。
    previewTimer_.setSingleShot(true);
    previewTimer_.setInterval(35);
    connect(&previewTimer_, &QTimer::timeout, this, &Canvas::updateCurvePreview);
}

void Canvas::report(const std::exception &error)
{
    if (note)
        note(QString::fromUtf8(error.what()));
}

void Canvas::setOrtho(bool enabled)
{
    ortho_ = enabled;
    preview_.reset();
    hit_.reset();
    update();
}

void Canvas::setSnapping(bool enabled)
{
    snapping_ = enabled;
    preview_.reset();
    hit_.reset();
    update();
}

void Canvas::cancelPreview()
{
    clearCurvePreview();
    points_.clear();
    offset_.reset();
    filletFirst_.reset();
    filletRadius_.reset();
    preview_.reset();
    hit_.reset();
    cancelGesture();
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
    cursor_ = {-1, -1};
    hit_.reset();
    update();
    clearCurvePreview();
    preview_.reset();
    QWidget::leaveEvent(event);
}

void Canvas::setAssistantPreview(std::optional<Circle> circle, Polyline path, double originalRadius)
{
    if (circle)
        validatePlanar(*circle);
    if (!path.points.empty())
        validatePlanar(path);
    assistantCircle_ = circle;
    assistantOriginalRadius_ = originalRadius;
    assistantPath_ = std::move(path);
    update();
}

void Canvas::locateAssistantPreview()
{
    if ((!assistantCircle_ && assistantPath_.points.empty()) || !ready())
        return;
    try
    {
        if (spatial_)
            switchMode(false);
        QPointF center;
        double radius = 0;
        if (assistantCircle_)
        {
            const auto &circle = *assistantCircle_;
            center = view.project(circle.center);
            auto edge = circle.center;
            edge.x += std::max(circle.radius, assistantOriginalRadius_);
            radius = QLineF(center, view.project(edge)).length();
        }
        else
        {
            QPointF low = view.project(assistantPath_.points.front()), high = low;
            for (auto point : assistantPath_.points)
            {
                const auto p = view.project(point);
                low = {std::min(low.x(), p.x()), std::min(low.y(), p.y())};
                high = {std::max(high.x(), p.x()), std::max(high.y(), p.y())};
            }
            center = (low + high) / 2;
            radius = std::max(high.x() - low.x(), high.y() - low.y()) / 2;
        }
        if (!std::isfinite(radius) || radius <= 0)
            throw std::runtime_error("当前视图无法定位预览，请检查坐标和尺寸");
        // 内核视口使用物理像素。仅应用户要求移动视图，取消任务不需要恢复数据库。
        const auto ratio = devicePixelRatioF();
        const QPointF anchor = QPointF(width(), height()) * (ratio / 2);
        view.pan(anchor - center);
        view.zoomAt(anchor, 0.32 * std::min(width(), height()) * ratio / radius);
        refresh();
    }
    catch (const std::exception &error)
    {
        report(error);
    }
}

void Canvas::refresh(bool fit)
{
    if (move_)
        cancelGesture();
    // 平移、缩放和环绕不改变图纸版本，避免每一帧重新遍历模型空间。
    if (spatialRevision_ != session.revision())
    {
        const auto &model = session.model();
        visibleSolid_ = std::any_of(model.entities.begin(), model.entities.end(), [&](const auto &entry)
                                    { return std::holds_alternative<SolidInfo>(entry.second.geometry) && model.visible(entry.first); });
        spatialRevision_ = session.revision();
    }
    clearCurvePreview();
    if (snapRevision_ != session.revision())
        snapIndex_.reset();
    preview_.reset();
    hit_.reset();
    try
    {
        const auto ratio = devicePixelRatioF();
        view.resize(qRound(width() * ratio), qRound(height() * ratio));
        if (initial_)
            view.orient(angles_, hidden_);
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

void Canvas::resizeEvent(QResizeEvent *)
{
    cancelGesture();
    syncViewBar();
    refresh(initial_);
}
} // namespace agentcad
