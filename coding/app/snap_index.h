#pragma once
#include <optional>
#include <pythonoda/oda/viewport.h>

namespace pythonoda
{
struct SnapHit
{
    Point3d point;
    QPointF pixel;
    bool center;
};

// 每次视图或图形变化后按需投影一次。移动光标只查询邻近的屏幕区域。
class SnapIndex final
{
public:
    explicit SnapIndex(const ModelSnapshot &model, const oda::Viewport &view, double ratio, const QRect &bounds);
    std::optional<SnapHit> nearest(QPointF cursor) const;

private:
    std::vector<SnapHit> points_;
};
} // namespace pythonoda
