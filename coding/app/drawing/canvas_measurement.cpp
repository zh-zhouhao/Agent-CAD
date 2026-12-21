#include "drawing/canvas.h"
#include <stdexcept>

namespace agentcad
{
const Canvas::Measurement *Canvas::measurement()
{
    // 选集或模型一旦变更就丢弃旧报告，重新选中相同句柄也不能复活上次的读数。
    if (measurement_ && (measurement_->revision != session.revision() || measurement_->selection != session.selection()))
        measurement_.reset();
    return measurement_ ? &measurement_->result : nullptr;
}

void Canvas::measureSelection(bool distance)
{
    const auto &ids = session.selection();
    if (ids.size() != (distance ? 2u : 1u))
        throw std::invalid_argument(distance ? "请按住 Shift 选择两个三维实体再测量间距" : "请先选择一个三维实体");
    const auto first = *ids.begin();
    const auto handle = QString::fromStdString(formatHandle(first));
    Measurement result;
    QString message;
    if (distance)
    {
        const auto second = *ids.rbegin();
        const auto gap = session.document().clearance(first, second);
        result = gap;
        message = QString("实体 %1 与 %2  最小间距 %3 mm")
                      .arg(handle, QString::fromStdString(formatHandle(second)))
                      .arg(gap.distance, 0, 'g', 10);
        if (gap.distance == 0)
            message += "。输入 INTERFERE 区分接触与体积干涉";
    }
    else
    {
        const auto info = session.document().inspectSolid(first);
        result = info;
        message = QString("实体 %1  %2  %3 个封闭体、%4 个面、%5 条边、%6 个顶点  表面积 %7 mm²  体积 %8 mm³")
                      .arg(handle, info.valid ? "拓扑有效" : "拓扑异常")
                      .arg(info.solids)
                      .arg(info.faces)
                      .arg(info.edges)
                      .arg(info.vertices)
                      .arg(info.area, 0, 'g', 10)
                      .arg(info.volume, 0, 'g', 10);
    }
    // 查询成功后再替换旧报告，失败时不清除用户已有的测量结果。
    cancelPreview();
    measurement_ = MeasurementRecord{session.revision(), ids, result};
    if (note)
        note(message + "。按 Esc 结束测量并保留选集");
    if (changed)
        changed();
    update();
}
} // namespace agentcad
