#pragma once
#include <QPainter>
#include <functional>
#include <agentcad/core/spatial.h>

namespace agentcad::ui
{
void paintSpatialAxes(QPainter &painter, QSize canvas, ViewAngles angles);
void paintSolidBounds(QPainter &painter, const Bounds3d &bounds, const std::function<QPointF(Point3d)> &project);
} // namespace agentcad::ui
