#include "drawing/snap_index.h"
#include <cmath>

namespace agentcad
{
/// 把捕捉类型转换成状态栏使用的中文名称。
/// @param kind 捕捉类型。
QString snapLabel(SnapKind kind)
{
    static constexpr const char *labels[] = {"端点", "交点", "圆心", "中点", "象限点", "垂足"};
    return QString::fromUtf8(labels[static_cast<int>(kind)]);
}

/// 把固定的逻辑像素拾取范围换算为模型距离。
/// @param view 用于反投影的视口。
/// @param logicalPixel 当前拾取的逻辑像素位置。
/// @param pixelRatio 设备像素比。
double snapTolerance(occt::Viewport &view, QPointF logicalPixel, double pixelRatio)
{
    // 视口使用设备像素，捕捉框按逻辑像素计。缩放或跨屏后重新换算模型距离。
    const auto a = view.onPlane(logicalPixel * pixelRatio);
    const auto b = view.onPlane((logicalPixel + QPointF(10, 0)) * pixelRatio);
    return std::hypot(b.x - a.x, b.y - a.y);
}
} // namespace agentcad
