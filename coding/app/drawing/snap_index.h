#pragma once
#include <QString>
#include <agentcad/core/snap_index.h>
#include <agentcad/occt/viewport.h>

namespace agentcad
{
QString snapLabel(SnapKind kind);
double snapTolerance(occt::Viewport &view, QPointF logicalPixel, double pixelRatio);
} // namespace agentcad
