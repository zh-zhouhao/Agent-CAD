#pragma once
#include <QPointF>
class QPainter;
class QSize;

namespace agentcad::ui
{
// 坐标由 视口的世界到设备变换投影，再换算到 Qt 逻辑像素。只作视图参照，不参与捕捉或工程保存。
/// 根据轴向投影绘制二维网格、坐标轴和刻度。
/// @param p 画布绘制器。
/// @param size 画布逻辑尺寸。
/// @param origin 模型原点的屏幕坐标。
/// @param xAxis 投影后的 X 轴单位向量。
/// @param yAxis 投影后的 Y 轴单位向量。
void paintDraftingGuides(QPainter &p, QSize size, QPointF origin, QPointF xAxis, QPointF yAxis);
} // namespace agentcad::ui
