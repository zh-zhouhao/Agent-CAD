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

struct Bounds3d
{
    Point3d minimum, maximum;
    Point3d center() const;
    Vector3d size() const;
    void include(const Bounds3d &other);
};

Bounds3d bounds(const Primitive &shape);
void validateExtrusion(double height);
void validateScale(Vector3d factors);
void validateDisplacement(Vector3d delta);
// 正角按从 first 指向 second 的轴使用右手定则。
Vector3d rotationAxis(Point3d first, Point3d second, double degrees);

// 相机朝向使用弧度。方位角为零时从 -Y 看向原点，俯视时保持 X 向右、Y 向上。
struct ViewAngles
{
    double azimuth = 0;
    double elevation = pi / 2;
    static ViewAngles isometric();
    ViewAngles orbit(double horizontal, double vertical) const;
    Vector3d eyeDirection() const;
    Vector3d upDirection() const;
};
} // namespace agentcad
