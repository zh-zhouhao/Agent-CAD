#pragma once
#include <QPointF>
class QPainter;
class QSize;

namespace pythonoda::ui
{
// 坐标由 ODA 世界到设备变换投影，再换算到 Qt 逻辑像素。只作视图参照，不参与捕捉或 DWG 输出。
void paintDraftingGuides(QPainter &p, QSize size, QPointF origin, QPointF xAxis, QPointF yAxis);
} // namespace pythonoda::ui
