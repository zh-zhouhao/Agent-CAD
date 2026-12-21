#pragma once
#include <optional>
#include <agentcad/core/model_snapshot.h>

namespace agentcad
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
    /// 返回脚本和界面捕捉类型映射使用的名称。
    const char *name() const;
};

// 使用世界坐标建索引。鼠标拾取将 10 个逻辑像素转换为模型距离，Python 可直接指定模型距离。
class SnapIndex final
{
public:
    /// 从可见二维几何提取特征点和可求交的边界。
    /// @param model 建索引使用的模型快照。
    explicit SnapIndex(const ModelSnapshot &model);
    /// 找出光标公差内最近的捕捉结果，并按基点计算垂足。
    /// @param cursor 光标的模型坐标。
    /// @param tolerance 捕捉距离，使用模型单位。
    /// @param base 可选的绘图基点。
    std::optional<SnapHit> nearest(Point3d cursor, double tolerance, std::optional<Point3d> base = {}) const;

private:
    struct Edge
    {
        Point3d start, end;
        std::optional<Arc> arc;
        double left, right, bottom, top;
        /// 判断候选点是否位于这条有限曲线的包围范围及扫角内。
        /// @param p 需要验证的交点或垂足。
        bool contains(Point3d p) const;
    };

    std::vector<SnapHit> points_;
    std::vector<Edge> edges_;
    std::vector<double> maxRight_;
};
} // namespace agentcad
