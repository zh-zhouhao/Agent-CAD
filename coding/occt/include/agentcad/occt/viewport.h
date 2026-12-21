#pragma once
#include <QImage>
#include <QPainterPath>
#include <QPointF>
#include <agentcad/occt/document.h>

namespace agentcad::occt
{
// 视口位置与比例仅属于相机。二维和三维各自保存取景，不写入图纸或编辑历史。
struct Framing
{
    Point3d target;
    double scale = 1;
};

// 坐标均为物理像素，原点在左上角。DPI 转换由窗口边界完成。
class Viewport final
{
public:
    explicit Viewport(const Document &document);
    ~Viewport();
    Viewport(const Viewport &) = delete;
    Viewport &operator=(const Viewport &) = delete;
    void resize(int width, int height);
    void fit();
    void orient(ViewAngles angles, bool hiddenLinesRemoved = false);
    void setShaded(bool enabled);
    void zoomAt(QPointF anchor, double factor);
    void pan(QPointF delta);
    [[nodiscard]] Framing framing() const;
    void restore(Framing frame);
    [[nodiscard]] QImage render();
    // 环绕期间复用三角网格，松开后由 render 重建精确轮廓与拾取数据。
    [[nodiscard]] QImage renderOrbitPreview();
    [[nodiscard]] Vector3d screenDisplacement(QPointF pixels) const;
    [[nodiscard]] QPointF projectVector(Vector3d delta) const;
    [[nodiscard]] QPainterPath outline(Handle id) const;
    [[nodiscard]] std::optional<Handle> pick(QPoint pixel, int radius) const;
    [[nodiscard]] std::optional<Handle> surfaceAt(QPoint pixel) const;
    [[nodiscard]] QPointF project(Point3d point) const;
    [[nodiscard]] Point3d onPlane(QPointF pixel) const;
    [[nodiscard]] std::vector<Handle> select(QPoint from, QPoint to, bool crossing) const;

private:
    QImage renderFrame(bool preview);
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace agentcad::occt
