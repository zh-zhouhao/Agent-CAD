#pragma once
#include <QPainter>
#include <functional>
#include <pythonoda/core/spatial.h>

namespace pythonoda::ui
{
void paintSpatialAxes(QPainter &painter, QSize canvas, ViewAngles angles, bool hidden);
void paintSolidBounds(QPainter &painter, const Bounds3d &bounds, const std::function<QPointF(Point3d)> &project);
} // namespace pythonoda::ui
