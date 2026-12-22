#include "drawing/canvas.h"
#include "ui/drafting_guides.h"
#include "ui/spatial_overlay.h"
#include <QPainter>
#include <algorithm>
#include <cmath>

namespace agentcad
{
/// 绘制内核视口图像并叠加选集、工具和临时预览。
/// 第 1 个参数为 Qt 绘制事件，本函数根据当前画布状态绘制。
void Canvas::paintEvent(QPaintEvent *)
{
    if (orbit_ && orbit_->pendingFrame)
    {
        orbit_->pendingFrame = false;
        try
        {
            frame_ = view.renderOrbitPreview();
        }
        catch (const std::exception &error)
        {
            // 网格生成失败时恢复原相机，允许用户继续使用精确线框。
            cancelGesture();
            report(error);
        }
    }
    QPainter p(this);
    p.fillRect(rect(), QColor("#18212d"));
    if (frame_.isNull())
    {
        p.setPen(Qt::white);
        p.drawText(rect(), Qt::AlignCenter, "视图不可用，请检查命令记录");
        return;
    }
    p.drawImage(rect(), frame_);
    p.setRenderHint(QPainter::Antialiasing);
    const auto ratio = devicePixelRatioF();
    // 把模型坐标投影为 Qt 绘制使用的逻辑像素。
    // 参数 point 为模型空间点。
    auto project = [&](Point3d point) { return view.project(point) / ratio; };
    // 把 XY 平面上的圆投影到画布。
    // 参数 center 为圆心，radius 为模型半径。
    auto ring = [&](Point3d center, double radius)
    {
        Point3d edge = center;
        edge.x += radius;
        const auto origin = project(center), u = project(edge) - origin;
        const auto v = project({center.x, center.y + radius, center.z}) - origin;
        // 正交相机下圆投影为椭圆，侧视时退化成线段。
        if (topView())
            p.drawEllipse(origin, QLineF(QPointF(), u).length(), QLineF(QPointF(), u).length());
        else
        {
            QPolygonF path;
            for (int i = 0; i <= 96; ++i)
            {
                const auto angle = 2 * pi * i / 96;
                path << origin + u * std::cos(angle) + v * std::sin(angle);
            }
            p.drawPolyline(path);
        }
    };
    // 正式几何来自文档内核。Qt 叠加临时框选和绘制预览，不产生撤销记录。
    try
    {
        if (spatial_)
            ui::paintSpatialAxes(p, size(), angles_);
        else if (guides_)
            ui::paintDraftingGuides(p, size(), project({0, 0, 0}), project({1, 0, 0}), project({0, 1, 0}));
        // 根据投影半径决定采样密度，再绘制圆弧折线。
        // 参数 arc 为包含圆心、半径、起点角和扫角的圆弧。
        auto drawArc = [&](const Arc &arc)
        {
            QPolygonF samples;
            const auto radius = QLineF(project(arc.center), project(arcPoint(arc, 0))).length();
            const int count = static_cast<int>(std::clamp(std::ceil(arc.sweep * std::sqrt(radius)), 12.0, 2048.0));
            for (int i = 0; i <= count; ++i)
                samples << project(arcPoint(arc, double(i) / count));
            p.drawPolyline(samples);
        };
        // 投影并绘制折线，需要闭合时补上首尾一段。
        // 参数 points 为按连接顺序排列的模型顶点，closed 为是否闭合折线。
        auto stroke = [&](const std::vector<Point3d> &points, bool closed)
        {
            QPolygonF vertices;
            for (auto point : points)
                vertices << project(point);
            if (closed && !vertices.empty())
                vertices << vertices.first();
            p.drawPolyline(vertices);
        };
        // 在模型点的投影位置画固定屏幕大小的方形夹点。
        // 参数 point 为夹点对应的模型点。
        auto grip = [&](Point3d point) { p.drawRect(QRectF(project(point) - QPointF(4, 4), QSizeF(8, 8))); };
        // 绘制尺寸线和夹点，按标注类型补充延伸线。
        // 参数 dim 为标注的类型与几何位置，value 为是否同时显示测量值。
        auto drawDim = [&](const Dimension &dim, bool value)
        {
            const auto a = dim.first, b = dim.second;
            const auto angle = dim.kind == DimensionKind::Aligned ? std::atan2(b.y - a.y, b.x - a.x) : dim.rotation;
            const auto co = std::cos(angle), si = std::sin(angle);
            // 沿标注轴投影端点，找出延伸线与尺寸线相交的位置。
            // 参数 q 为要投影的模型点。
            auto projectToDim = [&](Point3d q)
            {
                const auto t = (q.x - dim.location.x) * co + (q.y - dim.location.y) * si;
                return Point3d{dim.location.x + t * co, dim.location.y + t * si};
            };
            auto left = a, right = b;
            if (dim.kind == DimensionKind::Linear || dim.kind == DimensionKind::Aligned)
            {
                left = projectToDim(a);
                right = projectToDim(b);
                p.drawLine(project(a), project(left));
                p.drawLine(project(b), project(right));
            }
            else if (dim.kind == DimensionKind::Diameter)
                left = {2 * a.x - b.x, 2 * a.y - b.y};
            p.drawLine(project(left), project(right));
            grip(left);
            grip(right);
            if (value)
                p.drawText((project(left) + project(right)) / 2 + QPointF(5, -6), QString::number(dim.measurement(), 'g', 8));
        };
        // 根据实体几何类型绘制交互叠加轮廓。
        // 参数 entity 为要叠画的实体信息。
        auto drawEntity = [&](const EntityInfo &entity)
        {
            const auto &geometry = entity.geometry;
            if (auto *line = std::get_if<Line>(&geometry))
                p.drawLine(project(line->start), project(line->end));
            else if (auto *circle = std::get_if<Circle>(&geometry); circle && circle->normal.z == 1)
                ring(circle->center, circle->radius);
            else if (auto *solid = std::get_if<SolidInfo>(&geometry); solid && solid->extents)
                ui::paintSolidBounds(p, *solid->extents, project);
            else if (entity.planar())
            {
                if (auto *d = std::get_if<Dimension>(&geometry))
                    drawDim(*d, false);
                if (auto *t = std::get_if<TextLabel>(&geometry))
                    grip(t->position);
                if (auto *b = std::get_if<BlockInstance>(&geometry))
                    grip(b->position);
                if (auto *arc = std::get_if<Arc>(&geometry))
                    drawArc(*arc);
                if (auto *path = std::get_if<Polyline>(&geometry))
                    stroke(path->points, path->closed);
            }
        };
        // 遍历当前选集，在画布上叠画各选中实体的轮廓。
        auto drawSelection = [&]
        {
            for (auto handle : session.selection())
                drawEntity(session.model().entities.at(handle));
        };
        p.setPen(QPen(QColor("#48d8f2"), 2));
        drawSelection();
        const auto *report = measurement();
        if (spatial_ && !drawingTool() && !orbit_ && !pan_ && !box_ && !report && !inspectionKind_)
            MoveGesture::paintHandles(p, session, view, ratio, cursor_);
        if (move_)
            move_->paint(p, view, cursor_);
        if (spatial_ && !move_)
        {
            p.save();
            auto caption = [&](QPointF anchor, const QString &text, QColor background)
            {
                auto box = p.fontMetrics().boundingRect(text).adjusted(-8, -4, 8, 4);
                box.moveCenter(anchor.toPoint());
                box.moveLeft(std::clamp(box.left(), 4, std::max(4, width() - box.width() - 4)));
                box.moveTop(std::clamp(box.top(), 4, std::max(4, height() - box.height() - 4)));
                p.fillRect(box, background);
                p.drawText(box, Qt::AlignCenter, text);
            };
            if (inspectionKind_)
            {
                p.setPen(QColor("#b4edf6"));
                caption(QPointF(width() / 2., height() - 25), inspectionPrompt(), QColor("#223748"));
            }
            p.setPen(QPen(QColor("#ffcf70"), 2));
            if (const auto *gap = std::get_if<Clearance>(report))
            {
                // 最近点保存在模型空间，环绕和缩放时只重新投影，不重复运行几何算法。
                const auto a = project(gap->first), b = project(gap->second);
                p.drawLine(a, b);
                p.drawEllipse(a, 4, 4);
                p.drawEllipse(b, 4, 4);
                const auto label = QString("%1 mm").arg(gap->distance, 0, 'g', 8);
                caption((a + b) / 2 + QPointF(0, -20), label, QColor("#30281c"));
            }
            else if (const auto *hit = std::get_if<occt::TopologyHit>(report))
            {
                const auto at = project(hit->point);
                if (!hit->edgePreview.empty())
                    stroke(hit->edgePreview, false);
                p.drawEllipse(at, 5, 5);
                if (rect().contains(at.toPoint()))
                    caption(at + QPointF(0, at.y() < 75 ? 23 : -23), inspectionLabel(*hit), QColor("#30281c"));
            }
            p.restore();
        }
        if (filletFirst_ && session.model().visible(*filletFirst_))
            drawEntity(session.model().entities.at(*filletFirst_));
        if (preview_ && (tool_ == Tool::Text || tool_ == Tool::Insert || tool_ == Tool::Block || tool_ == Tool::Polar))
        {
            grip(*preview_);
            if (tool_ == Tool::Text || tool_ == Tool::Insert)
                p.drawText(project(*preview_) + QPointF(7, -6), QString::fromStdWString(tool_ == Tool::Text ? label_.content : insert_.name));
        }
        if (preview_ && (tool_ == Tool::DimRadius || tool_ == Tool::DimDiameter))
        {
            try
            {
                auto d = dimensionAt(*preview_);
                drawDim(d, true);
                p.drawLine(project(d.second), project(*preview_));
            }
            catch (const std::invalid_argument &)
            {
            }
        }
        if (trimTarget_)
        {
            // 红色底线中没有被绿色保留段覆盖的部分，就是将要删除的区段。
            p.setPen(QPen(QColor("#ff8072"), 2));
            drawEntity(session.model().entities.at(*trimTarget_));
        }
        if (!resultPreview_.empty())
        {
            p.setPen(QPen(QColor("#77ebae"), 2.5, trimTarget_ ? Qt::SolidLine : Qt::DashLine));
            for (const auto &entity : resultPreview_)
                drawEntity(entity);
        }
        if (!assistantPath_.points.empty())
        {
            p.setPen(QPen(QColor("#77ebae"), 2, Qt::DashLine));
            stroke(assistantPath_.points, assistantPath_.closed);
        }
        if (assistantCircle_)
        {
            const auto &circle = *assistantCircle_;
            const auto center = project(circle.center);
            const QColor green("#77ebae");
            const double radius = QLineF(center, project({circle.center.x + circle.radius, circle.center.y})).length();
            const QRectF bounds(center - QPointF(radius, radius), QSizeF(2 * radius, 2 * radius));
            // 圆可能远在视野外。避免向 Qt 提交超大虚线圆，定位前仍给出可见提示。
            if (bounds.intersects(rect()) && radius <= 4.0 * std::max(width(), height()))
            {
                p.setPen(QPen(green, 2, Qt::DashLine));
                ring(circle.center, circle.radius);
                p.setPen(QPen(green, 1.5));
                p.drawLine(center - QPointF(7, 0), center + QPointF(7, 0));
                p.drawLine(center - QPointF(0, 7), center + QPointF(0, 7));
                p.drawText(center + QPointF(10, -10), QString("预览  R%1").arg(circle.radius, 0, 'g', 10));
            }
            if (radius < 4 || !QRectF(rect()).contains(bounds))
            {
                p.setPen(green);
                p.drawText(QPointF(12, 68), "请在 AI 助手点击“定位预览”查看完整圆");
            }
        }
        if (assistantSphere_)
        {
            const auto &sphere = *assistantSphere_;
            const auto center = project(sphere.center);
            const Point3d edge{sphere.center.x + sphere.radius * std::cos(angles_.azimuth),
                               sphere.center.y + sphere.radius * std::sin(angles_.azimuth), sphere.center.z};
            const double radius = QLineF(center, project(edge)).length();
            const QRectF bounds(center - QPointF(radius, radius), QSizeF(2 * radius, 2 * radius));
            const QColor green("#77ebae");
            if (bounds.intersects(rect()) && radius <= 4.0 * std::max(width(), height()))
            {
                p.setPen(QPen(green, 2, Qt::DashLine));
                p.drawEllipse(center, radius, radius);
                p.setPen(QPen(green, 1.5));
                p.drawLine(center - QPointF(7, 0), center + QPointF(7, 0));
                p.drawLine(center - QPointF(0, 7), center + QPointF(0, 7));
                p.drawText(center + QPointF(10, -10), QString("预览  球 R%1").arg(sphere.radius, 0, 'g', 10));
            }
            if (radius < 4 || !QRectF(rect()).contains(bounds))
            {
                p.setPen(green);
                p.drawText(QPointF(12, 68), "请在 AI 助手点击“定位预览”查看完整球体");
            }
        }
        if (!points_.empty() && tool_ != Tool::Fillet)
        {
            p.setPen(QPen(QColor("#60d8ed"), 1.3, Qt::DashLine));
            const auto base = points_.back();
            const auto end = preview_.value_or(base);
            const auto dx = end.x - base.x, dy = end.y - base.y;
            if (tool_ == Tool::Rectangle)
                stroke({base, {end.x, base.y}, end, {base.x, end.y}}, true);
            else if ((tool_ == Tool::DimHorizontal || tool_ == Tool::DimVertical || tool_ == Tool::DimAligned) && points_.size() == 2)
                drawDim(dimensionAt(end), true);
            else if (tool_ == Tool::Arc && points_.size() == 2)
            {
                try
                {
                    drawArc(threePointArc(points_.front(), base, end));
                }
                catch (const std::invalid_argument &)
                {
                    stroke({points_.front(), base, end}, false);
                }
            }
            else
            {
                stroke(points_, false);
                p.drawLine(project(base), project(end));
                if (tool_ == Tool::Circle)
                    ring(base, std::hypot(dx, dy));
                else if (preview_ && (tool_ == Tool::Copy || tool_ == Tool::Rotate || tool_ == Tool::Mirror))
                {
                    p.save();
                    if (tool_ == Tool::Copy)
                        p.translate(project(end) - project(base));
                    else
                    {
                        p.translate(project(base));
                        p.rotate(-std::atan2(dy, dx) * 180 / pi);
                        if (tool_ == Tool::Mirror)
                        {
                            p.scale(1, -1);
                            p.rotate(std::atan2(dy, dx) * 180 / pi);
                        }
                        p.translate(-project(base));
                    }
                    drawSelection();
                    p.restore();
                }
            }
            p.setPen(QPen(QColor("#88e1fa"), 1.6));
            p.drawEllipse(project(base), 3, 3);
        }
        if (hit_)
        {
            const auto pos = project(hit_->point);
            p.setPen(QPen(QColor("#ffcd58"), 2));
            if (hit_->kind == SnapKind::Center)
                p.drawEllipse(pos, 6, 6);
            else if (hit_->kind == SnapKind::Intersection)
            {
                p.drawLine(pos - QPointF(5, 5), pos + QPointF(5, 5));
                p.drawLine(pos - QPointF(-5, 5), pos + QPointF(-5, 5));
            }
            else if (hit_->kind == SnapKind::Midpoint)
                p.drawPolygon(QPolygonF({pos + QPointF(0, -6), pos + QPointF(6, 5), pos + QPointF(-6, 5)}));
            else
                p.drawRect(QRectF(pos - QPointF(5, 5), QSizeF(10, 10)));
            p.drawText(pos + QPointF(10, -10), snapLabel(hit_->kind));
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
} // namespace agentcad
