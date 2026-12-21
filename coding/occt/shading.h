#pragma once
#include "model.h"
#include <QImage>
#include <QTransform>
#include <array>
#include <set>

namespace agentcad::occt
{
class SurfaceRenderer
{
public:
    /// 将三角网格按当前相机光栅化，并生成深度和拾取信息。
    /// @param image 承接着色结果的图像。
    /// @param model 待渲染模型版本。
    /// @param angles 相机朝向。
    /// @param screen 从相机平面到屏幕的变换。
    /// @param excluded 当前视口临时隐藏的对象，不写入颜色、深度或拾取缓冲。
    void draw(QImage &image, const std::shared_ptr<const Model> &model, ViewAngles angles, const QTransform &screen,
              const std::set<Handle> &excluded);
    /// 丢弃当前着色帧的像素拾取数据。
    void invalidate();
    /// 汇总屏幕矩形内最前层表面对应的实体句柄。
    /// @param pixels 设备像素坐标下的矩形。
    std::set<Handle> hits(QRect pixels) const;
    /// 轮廓边和顶点可能恰好投影在着色像素外，允许在限定的圆内寻找最近的可见像素。
    std::optional<QPoint> nearestPixel(QPoint center, int radius) const;

private:
    struct Vertex
    {
        Point3d position;
        Vector3d normal;
    };

    struct Triangle
    {
        std::array<Vertex, 3> corners;
        Handle id;
    };

    std::vector<Triangle> mesh_;
    std::weak_ptr<const Model> cached_;
    QSize size_;
    std::vector<Handle> owners_;
    /// 在模型版本变化时重新生成实体三角网格缓存。
    /// @param model 需着色的不可变模型版本。
    void updateMesh(const std::shared_ptr<const Model> &model);
};
} // namespace agentcad::occt
