#pragma once
#include <agentcad/core/geometry.h>
#include <variant>

namespace agentcad
{
// 长方体以最小角定位，圆柱以底面圆心定位。尺寸沿世界坐标正轴展开。
struct Box
{
    Point3d corner;
    double length, width, height;
};

struct Cylinder
{
    Point3d base;
    double radius, height;
};

struct Sphere
{
    Point3d center;
    double radius;
};

using Primitive = std::variant<Box, Cylinder, Sphere>;

// 只读检查按需计算，不随每一帧复制模型快照。计数按拓扑对象去重。
struct SolidInspection
{
    bool valid;
    int solids, faces, edges, vertices;
    double area, volume;
    Point3d centroid;
};

// 一对最近点对应传入的两个零件。零间距包括相切、相交和包含。
struct Clearance
{
    double distance;
    Point3d first, second;
};

struct Bounds3d
{
    Point3d minimum, maximum;
    /// 返回包围盒的空间中心。
    Point3d center() const;
    /// 返回包围盒沿世界坐标三轴的跨度。
    Vector3d size() const;
    /// 把当前包围盒扩大到包含另一范围。
    /// @param other 待纳入的包围盒。
    void include(const Bounds3d &other);
};

/// 按实体类型校验尺寸并计算三维包围盒。
/// @param shape 长方体、圆柱或球的几何描述。
Bounds3d bounds(const Primitive &shape);
/// 校验沿正向或反向拉伸的高度绝对值。
/// @param height 有符号拉伸高度。
void validateExtrusion(double height);
/// 校验三个世界轴上的缩放比例。
/// @param factors X、Y、Z 缩放倍率。
void validateScale(Vector3d factors);
/// 拒绝长度为非有限值的空间位移。
/// @param delta 待校验位移向量。
void validateDisplacement(Vector3d delta);
// 正角按从 first 指向 second 的轴使用右手定则。
/// 校验空间转角并返回右手旋转轴单位向量。
/// @param first 轴上起点。
/// @param second 轴上终点。
/// @param degrees 旋转角，单位为度。
Vector3d rotationAxis(Point3d first, Point3d second, double degrees);

// 相机朝向使用弧度。方位角为零时从 -Y 看向原点，俯视时保持 X 向右、Y 向上。
struct ViewAngles
{
    double azimuth = 0;
    double elevation = pi / 2;
    /// 返回三个世界轴等比例缩短的等轴测朝向。
    static ViewAngles isometric();
    /// 以当前朝向累加环绕量并约束俯仰角。
    /// @param horizontal 方位角增量，单位为弧度。
    /// @param vertical 俯仰角增量，单位为弧度。
    ViewAngles orbit(double horizontal, double vertical) const;
    /// 由方位角和仰角得到从观察目标指向相机的单位向量。
    Vector3d eyeDirection() const;
    /// 计算与视线正交的画面上方向，在极点仍有定义。
    Vector3d upDirection() const;
};
} // namespace agentcad
