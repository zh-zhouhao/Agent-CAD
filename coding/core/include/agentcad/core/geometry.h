#pragma once
#include <vector>

namespace agentcad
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

// 正 Z 圆弧按逆时针存储。弧度只在几何内核使用，命令行与 SDK 使用度数。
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
    // 保留多段线的弧段和线宽信息，不把带凸度的曲线当直线段编辑。
    std::vector<double> bulges;
    std::vector<double> widths;
};

/// 把角度归一到零至一周的半开区间。
/// @param radians 原角度，单位为弧度。
double positiveAngle(double radians);
/// 按相对扫角比例计算圆弧上的点。
/// @param arc 圆弧几何。
/// @param fraction 从起点起算的扫角比例。
Point3d arcPoint(const Arc &arc, double fraction);
/// 构造穿过中间点的三点弧，并统一为逆时针存储。
/// @param start 起点。
/// @param through 经过点。
/// @param end 终点。
Arc threePointArc(Point3d start, Point3d through, Point3d end);
/// 用两个对角点构造轴对齐的闭合矩形。
/// @param a 第一对角点。
/// @param b 第二对角点。
Polyline rectangle(Point3d a, Point3d b);
/// 将拾取点约束到过基点的水平线或垂直线。
/// @param base 正交基点。
/// @param point 待约束的二维点。
Point3d orthogonal(Point3d base, Point3d point);
/// 校验由直线段组成的二维多段线。
/// @param path 含顶点和闭合标志的多段线。
void validatePlanar(const Polyline &path);
/// 校验圆弧的平面、起始角、扫角和弧长。
/// @param arc 待编辑圆弧。
void validatePlanar(const Arc &arc);

// 距离阈值按图形单位解释。它只用于长度校验和往返比较，不能用于消除已有对象的微小高程。
constexpr double distanceTolerance = 1e-9;
/// 校验直线的二维坐标、法向和最小长度。
/// @param line 待编辑直线。
void validatePlanar(const Line &line);
/// 校验圆的二维圆心、法向和最小半径。
/// @param circle 待编辑圆。
void validatePlanar(const Circle &circle);
} // namespace agentcad
