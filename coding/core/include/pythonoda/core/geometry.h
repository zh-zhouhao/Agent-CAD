#pragma once

namespace pythonoda
{
// 值类型在 UI、命令、数据库和脚本之间传递。读取时保留空间数据，写入时才检查首版的平面限制。
struct Point3d
{
    double x = 0;
    double y = 0;
    double z = 0;
};

struct Vector3d
{
    double x = 0;
    double y = 0;
    double z = 0;
};

struct Line
{
    Point3d start;
    Point3d end;
    Vector3d normal{0, 0, 1};
};

struct Circle
{
    Point3d center;
    double radius = 0;
    Vector3d normal{0, 0, 1};
};

// 距离阈值按图形单位解释。它只用于长度校验和往返比较，不能用于消除已有对象的微小高程。
constexpr double distanceTolerance = 1e-9;
void validatePlanar(const Line &line);
void validatePlanar(const Circle &circle);
} // namespace pythonoda
