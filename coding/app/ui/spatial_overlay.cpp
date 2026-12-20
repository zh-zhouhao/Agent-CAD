#include "spatial_overlay.h"
#include <cmath>

namespace pythonoda::ui
{
void paintSpatialAxes(QPainter &p, QSize canvas, ViewAngles angles, bool hidden)
{
    p.save();
    const QPointF origin(58, canvas.height() - 61);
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
    p.setPen(QColor("#bfcede"));
    p.drawText(QRect(0, 10, canvas.width() - 14, 21), Qt::AlignRight, hidden ? "三维  /  消隐" : "三维  /  线框");
    p.restore();
}

void paintSolidBounds(QPainter &p, const Bounds3d &bounds, const std::function<QPointF(Point3d)> &project)
{
    const auto a = bounds.minimum, b = bounds.maximum;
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
} // namespace pythonoda::ui
