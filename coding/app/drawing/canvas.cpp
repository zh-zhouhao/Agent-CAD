#include "drawing/canvas.h"
#include "ui/view_bar.h"
#include <algorithm>
#include <cmath>

namespace agentcad
{
/// 为图纸创建命令会话、内核视口和画布交互控件。
/// @param drawing 移交给会话的图纸文档。
/// @param name 标签显示名。
/// @param recovered 是否由恢复快照创建。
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
                               // 接收视图栏命令，执行后恢复画布焦点，失败时报告并刷新视图栏。
                               // 参数 command 为视图栏发出的命令文本。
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

/// 将画布操作失败的原因报告给上层。
/// @param error 捕获的业务异常。
void Canvas::report(const std::exception &error)
{
    if (note)
        note(QString::fromUtf8(error.what()));
}

/// 切换鼠标绘图的水平或垂直约束。
/// @param enabled 是否启用正交。
void Canvas::setOrtho(bool enabled)
{
    ortho_ = enabled;
    preview_.reset();
    hit_.reset();
    update();
}

/// 切换二维鼠标拾取的对象捕捉。
/// @param enabled 是否启用捕捉。
void Canvas::setSnapping(bool enabled)
{
    snapping_ = enabled;
    preview_.reset();
    hit_.reset();
    update();
}

/// 清空未完成的交互工具输入、拾取点和临时预览。
void Canvas::cancelPreview()
{
    inspectionKind_.reset();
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

/// 画布隐藏时清理临时手势并转发隐藏事件。
/// @param event Qt 隐藏事件。
void Canvas::hideEvent(QHideEvent *event)
{
    cancelPreview();
    QWidget::hideEvent(event);
}

/// 鼠标离开画布时清除悬停状态并刷新临时叠加。
/// @param event Qt 离开事件。
void Canvas::leaveEvent(QEvent *event)
{
    cursor_ = {-1, -1};
    hit_.reset();
    update();
    clearCurvePreview();
    preview_.reset();
    QWidget::leaveEvent(event);
}

/// 更新助手预览用的二维圆、三维球体或多段线及原半径，随后重绘。
/// @param circle 可选的圆预览。
/// @param path 多段线预览。
/// @param originalRadius 供对比显示的原圆半径。
/// @param sphere 可选的三维球体预览。
void Canvas::setAssistantPreview(std::optional<Circle> circle, Polyline path, double originalRadius,
                                 std::optional<Sphere> sphere)
{
    if (circle)
        validatePlanar(*circle);
    if (!path.points.empty())
        validatePlanar(path);
    assistantCircle_ = circle;
    assistantSphere_ = sphere;
    assistantOriginalRadius_ = originalRadius;
    assistantPath_ = std::move(path);
    update();
}

/// 调整取景，使当前助手方案的预览几何可见。
void Canvas::locateAssistantPreview()
{
    if ((!assistantCircle_ && !assistantSphere_ && assistantPath_.points.empty()) || !ready())
        return;
    try
    {
        if (assistantSphere_)
        {
            if (!spatial_)
                switchMode(true);
        }
        else if (spatial_)
            switchMode(false);
        QPointF center;
        double radius = 0;
        if (assistantSphere_)
        {
            const auto &sphere = *assistantSphere_;
            center = view.project(sphere.center);
            const Point3d edge{sphere.center.x + sphere.radius * std::cos(angles_.azimuth),
                               sphere.center.y + sphere.radius * std::sin(angles_.azimuth), sphere.center.z};
            radius = QLineF(center, view.project(edge)).length();
        }
        else if (assistantCircle_)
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

/// 根据画布尺寸、相机和文档修订刷新视口像素及交互缓存。
/// @param fit 是否将相机适配到当前可见图形。
void Canvas::refresh(bool fit)
{
    if (move_)
        cancelGesture();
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

/// 画布尺寸变化后刷新视口和相关控件位置。
/// 第 1 个参数为 Qt 发送的尺寸变化事件，处理时读取画布当前尺寸。
void Canvas::resizeEvent(QResizeEvent *)
{
    cancelGesture();
    syncViewBar();
    refresh(initial_);
}
} // namespace agentcad
