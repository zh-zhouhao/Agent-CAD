#pragma once
#include <optional>
#include <pythonoda/core/model_snapshot.h>

namespace pythonoda
{
enum class SnapKind
{
    Endpoint,
    Intersection,
    Center,
    Midpoint,
    Quadrant,
    Perpendicular
};

struct SnapHit
{
    Point3d point;
    SnapKind kind;
    const char *name() const;
};

// 使用世界坐标建索引。鼠标拾取将 10 个逻辑像素转换为模型距离，Python 可直接指定模型距离。
class SnapIndex final
{
public:
    explicit SnapIndex(const ModelSnapshot &model);
    std::optional<SnapHit> nearest(Point3d cursor, double tolerance, std::optional<Point3d> base = {}) const;

private:
    struct Edge
    {
        Point3d start, end;
        std::optional<Arc> arc;
        double left, right, bottom, top;
        bool contains(Point3d p) const;
    };

    std::vector<SnapHit> points_;
    std::vector<Edge> edges_;
    std::vector<double> maxRight_;
};
} // namespace pythonoda
