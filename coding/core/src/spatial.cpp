#include <agentcad/core/spatial.h>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace agentcad
{
namespace
{
void checkSize(double value)
{
    if (!std::isfinite(value) || value < 1e-6)
        throw std::invalid_argument("实体尺寸必须是大于或等于 0.000001 的有限数值");
}

Bounds3d checked(Point3d a, Point3d b)
{
    // 极大坐标可能使尺寸在浮点加法中消失，不能把退化体交给建模内核。
    for (double size : {b.x - a.x, b.y - a.y, b.z - a.z})
        if (!std::isfinite(size) || size <= 0)
            throw std::invalid_argument("实体坐标超出范围或尺寸低于坐标精度");
    return {a, b};
}

Bounds3d measure(const Box &box)
{
    checkSize(box.length);
    checkSize(box.width);
    checkSize(box.height);
    const auto p = box.corner;
    return checked(p, {p.x + box.length, p.y + box.width, p.z + box.height});
}

Bounds3d measure(const Cylinder &c)
{
    checkSize(c.radius);
    checkSize(c.height);
    const auto p = c.base;
    return checked({p.x - c.radius, p.y - c.radius, p.z}, {p.x + c.radius, p.y + c.radius, p.z + c.height});
}

Bounds3d measure(const Sphere &s)
{
    checkSize(s.radius);
    const auto p = s.center;
    return checked({p.x - s.radius, p.y - s.radius, p.z - s.radius}, {p.x + s.radius, p.y + s.radius, p.z + s.radius});
}

double trig(double value)
{
    return std::abs(value) < 1e-15 ? 0 : value;
}
} // namespace

Point3d Bounds3d::center() const
{
    return {minimum.x + (maximum.x - minimum.x) / 2, minimum.y + (maximum.y - minimum.y) / 2, minimum.z + (maximum.z - minimum.z) / 2};
}

Vector3d Bounds3d::size() const
{
    return {maximum.x - minimum.x, maximum.y - minimum.y, maximum.z - minimum.z};
}

void Bounds3d::include(const Bounds3d &other)
{
    minimum = {std::min(minimum.x, other.minimum.x), std::min(minimum.y, other.minimum.y), std::min(minimum.z, other.minimum.z)};
    maximum = {std::max(maximum.x, other.maximum.x), std::max(maximum.y, other.maximum.y), std::max(maximum.z, other.maximum.z)};
}

Bounds3d bounds(const Primitive &shape)
{
    return std::visit([](const auto &item) { return measure(item); }, shape);
}

void validateExtrusion(double height)
{
    checkSize(std::abs(height));
}

void validateScale(Vector3d factors)
{
    for (auto value : {factors.x, factors.y, factors.z})
        if (!std::isfinite(value) || value <= 0)
            throw std::invalid_argument("三维缩放比例必须是正的有限数值");
    if (factors.x == 1 && factors.y == 1 && factors.z == 1)
        throw std::invalid_argument("缩放比例均为 1，尺寸未变化");
}

void validateDisplacement(Vector3d delta)
{
    if (!std::isfinite(std::hypot(delta.x, delta.y, delta.z)))
        throw std::invalid_argument("空间位移必须为有限值");
}

Vector3d rotationAxis(Point3d first, Point3d second, double degrees)
{
    const Vector3d d{second.x - first.x, second.y - first.y, second.z - first.z};
    const auto length = std::hypot(d.x, d.y, d.z);
    if (!std::isfinite(length) || length <= distanceTolerance)
        throw std::invalid_argument("旋转轴需要两个不同的有限空间点");
    if (!std::isfinite(degrees) || std::remainder(degrees, 360.0) == 0)
        throw std::invalid_argument("请输入有效旋转角度，不能为整圈");
    return {d.x / length, d.y / length, d.z / length};
}

ViewAngles ViewAngles::isometric()
{
    return {pi / 4, std::asin(1 / std::sqrt(3.0))};
}

ViewAngles ViewAngles::orbit(double horizontal, double vertical) const
{
    const auto yaw = azimuth + horizontal, pitch = elevation + vertical;
    if (!std::isfinite(yaw) || !std::isfinite(pitch))
        throw std::invalid_argument("视图角度无效");
    return {std::remainder(yaw, 2 * pi), std::clamp(pitch, -pi / 2, pi / 2)};
}

Vector3d ViewAngles::eyeDirection() const
{
    const auto c = trig(std::cos(elevation));
    return {trig(std::sin(azimuth)) * c, -trig(std::cos(azimuth)) * c, trig(std::sin(elevation))};
}

Vector3d ViewAngles::upDirection() const
{
    // 直接取纬向切线。正俯视和仰视时与 Z 轴做叉乘会退化成零向量。
    const auto s = trig(std::sin(elevation));
    return {-trig(std::sin(azimuth)) * s, trig(std::cos(azimuth)) * s, trig(std::cos(elevation))};
}
} // namespace agentcad
