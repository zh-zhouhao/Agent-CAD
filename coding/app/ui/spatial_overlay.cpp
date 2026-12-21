#include "spatial_overlay.h"
#include <cmath>

namespace agentcad::ui
{
/// 在视口角落绘制当前相机方向下的三维坐标轴。
/// @param p 画布绘制器。
/// @param canvas 画布逻辑尺寸。
/// @param angles 要表达的相机方向。
void paintSpatialAxes(QPainter &p, QSize canvas, ViewAngles angles)
{
    p.save();
    const QPointF origin(58, canvas.height() - 61);
    // 用屏幕方向绘制坐标轴和标签，略过投影长度过短的轴。
    // 参数 label 为轴标签，color 为轴线颜色，direction 为轴的屏幕投影方向。
    auto axis = [&](QString label, QColor color, QPointF direction)
    {
        if (std::hypot(direction.x(), direction.y()) < 0.15)
            return;
        p.setPen(QPen(color, 2, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(origin, origin + direction * 35);
        p.drawText(QRectF(origin + direction * 46 - QPointF(8, 9), QSizeF(16, 18)), Qt::AlignCenter, label);
    };
    const auto up = angles.upDirection();
    axis("X", "#ff8580", {std::cos(angles.azimuth), -up.x});
    axis("Y", "#80d894", {std::sin(angles.azimuth), -up.y});
    axis("Z", "#70baff", {0, -up.z});
    p.restore();
}

/// 投影并描画实体空间包围盒的边。
/// @param p 画布绘制器。
/// @param bounds 原始三维包围盒。
/// @param project 把模型点投影为屏幕点的回调。
void paintSolidBounds(QPainter &p, const Bounds3d &bounds, const std::function<QPointF(Point3d)> &project)
{
    const auto a = bounds.minimum, b = bounds.maximum;
    // 三个位分别选择 X、Y、Z 的最小或最大值，相差一位的顶点组成包围盒的一条边。
    QPointF vertices[8];
    for (int i = 0; i < 8; ++i)
        vertices[i] = project({i & 1 ? b.x : a.x, i & 2 ? b.y : a.y, i & 4 ? b.z : a.z});
    p.save();
    p.setPen(QPen(QColor("#48d8f2"), 1.3, Qt::DashLine));
    for (int i = 0; i < 8; ++i)
        for (int axis : {1, 2, 4})
            if (!(i & axis))
                p.drawLine(vertices[i], vertices[i | axis]);
    p.restore();
}
} // namespace agentcad::ui
