#pragma once
#include <QPainter>
#include <functional>
#include <agentcad/core/spatial.h>

namespace agentcad::ui
{
/// 在视口角落绘制当前相机方向下的三维坐标轴。
/// @param painter 画布绘制器。
/// @param canvas 画布逻辑尺寸。
/// @param angles 要表达的相机方向。
void paintSpatialAxes(QPainter &painter, QSize canvas, ViewAngles angles);
/// 投影并描画实体空间包围盒的边。
/// @param painter 画布绘制器。
/// @param bounds 原始三维包围盒。
/// @param project 把模型点投影为屏幕点的回调。
void paintSolidBounds(QPainter &painter, const Bounds3d &bounds, const std::function<QPointF(Point3d)> &project);
} // namespace agentcad::ui
