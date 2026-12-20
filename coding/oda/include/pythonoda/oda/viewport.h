#pragma once
#include <QImage>
#include <QPointF>
#include <pythonoda/oda/drawing.h>

namespace pythonoda::oda
{
// 坐标均为物理像素，原点在左上角。DPI 转换由窗口边界完成。
class Viewport final
{
public:
    explicit Viewport(Drawing &drawing);
    ~Viewport();
    Viewport(const Viewport &) = delete;
    Viewport &operator=(const Viewport &) = delete;
    void resize(int width, int height);
    void fit();
    void orient(ViewAngles angles, bool hiddenLinesRemoved = false);
#ifdef AGENT_OCCT
    void setShaded(bool enabled);
#endif
    void zoomAt(QPointF anchor, double factor);
    void pan(QPointF delta);
    [[nodiscard]] QImage render();
    [[nodiscard]] QPointF project(Point3d point) const;
    [[nodiscard]] Point3d onPlane(QPointF pixel) const;
    [[nodiscard]] std::vector<Handle> select(QPoint from, QPoint to, bool crossing) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace pythonoda::oda
