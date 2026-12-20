#include "snap_index.h"
#include <QLineF>
#include <algorithm>

namespace pythonoda
{
namespace
{
constexpr double radius = 10.0; // 逻辑像素，不随图纸单位或缩放比例变化。
}

SnapIndex::SnapIndex(const ModelSnapshot &model, const oda::Viewport &view, double ratio, const QRect &bounds)
{
    const auto add = [&](Point3d point, bool center)
    {
        const auto pixel = view.project(point) / ratio;
        if (QRectF(bounds).contains(pixel))
            points_.push_back({point, pixel, center});
    };
    for (const auto &[id, info] : model.entities)
    {
        if (!model.visible(id) || info.thickness != 0)
            continue;
        // 不把有高程或倾斜的空间对象投影成可编辑的二维点。
        if (auto *line = std::get_if<Line>(&info.geometry))
        {
            if (line->start.z == 0 && line->end.z == 0 && line->normal.z == 1 && line->normal.x == 0 && line->normal.y == 0)
            {
                add(line->start, false);
                add(line->end, false);
            }
        }
        if (auto *circle = std::get_if<Circle>(&info.geometry))
            if (circle->center.z == 0 && circle->normal.z == 1 && circle->normal.x == 0 && circle->normal.y == 0)
                add(circle->center, true);
    }
    std::stable_sort(points_.begin(), points_.end(), [](const auto &a, const auto &b) { return a.pixel.x() < b.pixel.x(); });
}

std::optional<SnapHit> SnapIndex::nearest(QPointF cursor) const
{
    auto it = std::lower_bound(points_.begin(), points_.end(), cursor.x() - radius, [](const auto &item, double x) { return item.pixel.x() < x; });
    std::optional<SnapHit> result;
    double best = radius;
    for (; it != points_.end() && it->pixel.x() <= cursor.x() + radius; ++it)
    {
        const auto distance = QLineF(cursor, it->pixel).length();
        if (distance <= best && (!result || distance < best))
        {
            result = *it;
            best = distance;
        }
    }
    return result;
}
} // namespace pythonoda
