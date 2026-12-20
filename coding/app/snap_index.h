#pragma once
#include <QString>
#include <pythonoda/core/snap_index.h>
#include <pythonoda/oda/viewport.h>

namespace pythonoda
{
QString snapLabel(SnapKind kind);
double snapTolerance(oda::Viewport &view, QPointF logicalPixel, double pixelRatio);
} // namespace pythonoda
