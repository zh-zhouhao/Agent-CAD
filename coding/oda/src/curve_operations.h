#pragma once
#include "drawing_impl.h"
#include <DbCurve.h>

namespace pythonoda::oda::detail
{
// 计算阶段只生成脱离数据库的曲线，无有效结果时不能清空重做栈。
void readGeometry(const OdDbEntity *entity, EntityInfo &info);
using Curves = std::vector<OdDbCurvePtr>;
Curves offset(OdDbCurve *source, const OffsetEntity &op);
Curves trim(OdDbCurve *source, const Curves &cutters, Point3d pick);
} // namespace pythonoda::oda::detail
