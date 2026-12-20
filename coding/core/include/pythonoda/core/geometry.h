#pragma once
#include <vector>

namespace pythonoda
{
// 值类型在 UI、命令、数据库和脚本之间传递。读取时保留空间数据，二维绘图与实体建模分别校验。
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

// ODA 的正 Z 圆弧按逆时针存储。弧度只在几何内核使用，命令行与 SDK 使用度数。
constexpr double pi = 3.14159265358979323846;

struct Arc
{
    Point3d center;
    double radius = 0;
    double start = 0;
    double sweep = 0;
    Vector3d normal{0, 0, 1};
};

struct Polyline
{
    std::vector<Point3d> points;
    bool closed = false;
    Vector3d normal{0, 0, 1};
    // 保留外部 DWG 的弧段和线宽信息，不把带凸度的曲线当直线段编辑。
    std::vector<double> bulges;
    std::vector<double> widths;
};

double positiveAngle(double radians);
Point3d arcPoint(const Arc &arc, double fraction);
Arc threePointArc(Point3d start, Point3d through, Point3d end);
Polyline rectangle(Point3d a, Point3d b);
Point3d orthogonal(Point3d base, Point3d point);
void validatePlanar(const Polyline &path);
void validatePlanar(const Arc &arc);

// 距离阈值按图形单位解释。它只用于长度校验和往返比较，不能用于消除已有对象的微小高程。
constexpr double distanceTolerance = 1e-9;
void validatePlanar(const Line &line);
void validatePlanar(const Circle &circle);
} // namespace pythonoda
