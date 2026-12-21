#pragma once
#include <QString>
#include <agentcad/core/snap_index.h>
#include <agentcad/occt/viewport.h>

namespace agentcad
{
/// 把捕捉类型转换成状态栏使用的中文名称。
/// @param kind 捕捉类型。
QString snapLabel(SnapKind kind);
/// 把固定的逻辑像素拾取范围换算为模型距离。
/// @param view 用于反投影的视口。
/// @param logicalPixel 当前拾取的逻辑像素位置。
/// @param pixelRatio 设备像素比。
double snapTolerance(occt::Viewport &view, QPointF logicalPixel, double pixelRatio);
} // namespace agentcad
