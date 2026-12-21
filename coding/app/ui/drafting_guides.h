#pragma once
#include <QPointF>
class QPainter;
class QSize;

namespace agentcad::ui
{
// 坐标由 视口的世界到设备变换投影，再换算到 Qt 逻辑像素。只作视图参照，不参与捕捉或工程保存。
void paintDraftingGuides(QPainter &p, QSize size, QPointF origin, QPointF xAxis, QPointF yAxis);
} // namespace agentcad::ui
