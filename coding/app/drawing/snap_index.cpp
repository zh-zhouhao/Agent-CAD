#include "drawing/snap_index.h"
#include <cmath>

namespace pythonoda
{
QString snapLabel(SnapKind kind)
{
    static constexpr const char *labels[] = {"端点", "交点", "圆心", "中点", "象限点", "垂足"};
    return QString::fromUtf8(labels[static_cast<int>(kind)]);
}

double snapTolerance(oda::Viewport &view, QPointF logicalPixel, double pixelRatio)
{
    // 视口使用设备像素，捕捉框按逻辑像素计。缩放或跨屏后重新换算模型距离。
    const auto a = view.onPlane(logicalPixel * pixelRatio);
    const auto b = view.onPlane((logicalPixel + QPointF(10, 0)) * pixelRatio);
    return std::hypot(b.x - a.x, b.y - a.y);
}
} // namespace pythonoda
