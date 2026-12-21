#include "shading.h"
#include <BRepBuilderAPI_Copy.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <BRep_Tool.hxx>
#include <Poly_Triangulation.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <algorithm>
#include <cmath>
#include <limits>

namespace agentcad::occt
{
namespace
{
struct Sample
{
    QPointF pixel;
    double z, light;
};

/// 计算二维行列式供三角形覆盖测试。
/// @param a 第一二维向量。
/// @param b 第二二维向量。
double det(QPointF a, QPointF b)
{
    return a.x() * b.y() - a.y() * b.x();
}

/// 把三维点或向量投影到给定方向。
/// @tparam V 提供 x、y、z 分量的点或向量类型。
/// @param p 提供坐标分量的值。
/// @param v 投影方向。
template <class V> double dot(const V &p, Vector3d v)
{
    return p.x * v.x + p.y * v.y + p.z * v.z;
}
} // namespace

/// 丢弃当前着色帧的像素拾取数据。
void SurfaceRenderer::invalidate()
{
    // QSize 默认值为 (-1, -1)，QRect 求交时可能将负尺寸规范化为覆盖原点的矩形。
    size_ = QSize(0, 0);
    owners_.clear();
}

/// 汇总屏幕矩形内最前层表面对应的实体句柄。
/// @param pixels 设备像素坐标下的矩形。
std::set<Handle> SurfaceRenderer::hits(QRect pixels) const
{
    std::set<Handle> ids;
    if (owners_.empty())
        return ids;
    const auto rect = pixels.intersected(QRect(QPoint(), size_));
    if (rect.isEmpty())
        return ids;
    for (int y = rect.top(); y <= rect.bottom(); ++y)
        for (int x = rect.left(); x <= rect.right(); ++x)
            if (auto id = owners_[y * size_.width() + x])
                ids.insert(id);
    return ids;
}

std::optional<QPoint> SurfaceRenderer::nearestPixel(QPoint center, int radius) const
{
    if (owners_.empty())
        return {};
    std::optional<QPoint> result;
    int best = radius * radius + 1;
    const QPoint pad(radius, radius);
    const auto rect = QRect(center - pad, center + pad).intersected(QRect(QPoint(), size_));
    for (int y = rect.top(); y <= rect.bottom(); ++y)
        for (int x = rect.left(); x <= rect.right(); ++x)
        {
            const QPoint delta = QPoint(x, y) - center;
            const int distance = QPoint::dotProduct(delta, delta);
            if (distance < best && owners_[y * size_.width() + x])
            {
                best = distance;
                result = QPoint(x, y);
            }
        }
    return result;
}

/// 在模型版本变化时重新生成实体三角网格缓存。
/// @param model 需着色的不可变模型版本。
void SurfaceRenderer::updateMesh(const std::shared_ptr<const Model> &model)
{
    if (cached_.lock() == model)
        return;
    cached_.reset();
    mesh_.clear();
    for (const auto &[id, body] : model->shapes)
    {
        if (!model->data.visible(id))
            continue;
        const auto &b = *std::get<SolidInfo>(model->data.entities.at(id).geometry).extents;
        const auto span = std::max({b.maximum.x - b.minimum.x, b.maximum.y - b.minimum.y, b.maximum.z - b.minimum.z});
        // OCCT 会将离散网格写到面上。复制拓扑使显示缓存永远不会改变建模、序列化和撤销使用的实体。
        auto copy = BRepBuilderAPI_Copy(body, false, false).Shape();
        BRepMesh_IncrementalMesh mesher(copy, std::max(1e-7, span * .00025), false, .085, false);
        if (!mesher.IsDone())
            throw std::runtime_error("实体三角化失败，请切换线框");
        for (TopExp_Explorer it(copy, TopAbs_FACE); it.More(); it.Next())
        {
            const auto &face = TopoDS::Face(it.Current());
            TopLoc_Location location;
            auto mesh = BRep_Tool::Triangulation(face, location);
            if (mesh.IsNull())
                throw std::runtime_error("实体面缺少网格");
            if (!mesh->HasNormals())
                mesh->ComputeNormals();
            // 把面网格的顶点和法向变换到模型空间，并处理反向面。
            // 参数 n 为OCCT 网格中的顶点编号。
            auto vertex = [&](int n)
            {
                auto p = mesh->Node(n).Transformed(location.Transformation());
                auto normal = mesh->Normal(n).Transformed(location.Transformation());
                if (face.Orientation() == TopAbs_REVERSED)
                    normal.Reverse();
                return Vertex{{p.X(), p.Y(), p.Z()}, {normal.X(), normal.Y(), normal.Z()}};
            };
            for (int n = 1; n <= mesh->NbTriangles(); ++n)
            {
                int a, bIndex, c;
                mesh->Triangle(n).Get(a, bIndex, c);
                mesh_.push_back({{vertex(a), vertex(bIndex), vertex(c)}, id});
            }
        }
    }
    cached_ = model;
}

/// 将三角网格按当前相机光栅化，并生成深度和拾取信息。
/// @param image 承接着色结果的图像。
/// @param model 待渲染模型版本。
/// @param angles 相机朝向。
/// @param screen 从相机平面到屏幕的变换。
void SurfaceRenderer::draw(QImage &image, const std::shared_ptr<const Model> &model, ViewAngles angles, const QTransform &screen,
                           const std::set<Handle> &excluded)
{
    invalidate();
    updateMesh(model);
    auto eye = angles.eyeDirection(), up = angles.upDirection();
    Vector3d right{std::cos(angles.azimuth), std::sin(angles.azimuth), 0};
    const int w = image.width(), h = image.height();
    owners_.assign(w * h, 0);
    std::vector<double> depth(w * h, -std::numeric_limits<double>::infinity());
    // 计算网格顶点的屏幕位置、视图深度和光照强度。
    // 参数 v 为含模型坐标与法向的网格顶点。
    auto sample = [&](const Vertex &v)
    {
        auto p = v.position;
        auto n = v.normal;
        double light = .36 + .56 * std::max(0., .55 * dot(n, eye) + .70 * dot(n, up) - .45 * dot(n, right)) + .08 * std::abs(dot(n, eye));
        return Sample{screen.map(QPointF(dot(p, right), -dot(p, up))), dot(p, eye), light};
    };
    // 正交相机下深度和亮度按重心坐标线性插值。每个像素记录最靠近观察者的实体，孔洞不会被包围盒误选。
    // 网格按实体连续存放。切换隔离状态时复用网格，只在进入下一实体时查询一次。
    Handle current = 0;
    bool skip = false;
    for (const auto &triangle : mesh_)
    {
        if (current != triangle.id)
        {
            current = triangle.id;
            skip = excluded.count(current) != 0;
        }
        if (skip)
            continue;
        auto a = sample(triangle.corners[0]), b = sample(triangle.corners[1]), c = sample(triangle.corners[2]);
        auto u = b.pixel - a.pixel, v = c.pixel - a.pixel;
        const double area = det(u, v);
        if (!std::isfinite(area) || std::abs(area) < 1e-9)
            continue;
        const int left = int(std::clamp(std::min({a.pixel.x(), b.pixel.x(), c.pixel.x()}), 0., double(w)));
        const int top = int(std::clamp(std::min({a.pixel.y(), b.pixel.y(), c.pixel.y()}), 0., double(h)));
        const int rightEdge = int(std::clamp(std::max({a.pixel.x(), b.pixel.x(), c.pixel.x()}), -1., double(w - 1)));
        const int bottom = int(std::clamp(std::max({a.pixel.y(), b.pixel.y(), c.pixel.y()}), -1., double(h - 1)));
        for (int y = top; y <= bottom; ++y)
        {
            auto row = reinterpret_cast<QRgb *>(image.scanLine(y));
            for (int x = left; x <= rightEdge; ++x)
            {
                auto r = QPointF(x + .5, y + .5) - a.pixel;
                double wb = det(r, v) / area, wc = det(u, r) / area, wa = 1 - wb - wc;
                if (wa < -1e-9 || wb < -1e-9 || wc < -1e-9)
                    continue;
                double z = a.z * wa + b.z * wb + c.z * wc;
                const int index = y * w + x;
                if (z <= depth[index])
                    continue;
                depth[index] = z;
                owners_[index] = triangle.id;
                const double k = std::clamp(wa * a.light + wb * b.light + wc * c.light, 0., 1.);
                row[x] = qRgb(int(148 * k), int(194 * k), int(225 * k));
            }
        }
    }
    size_ = image.size();
}
} // namespace agentcad::occt
