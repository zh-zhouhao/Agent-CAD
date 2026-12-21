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
    void draw(QImage &image, const std::shared_ptr<const Model> &model, ViewAngles angles, const QTransform &screen);
    void invalidate();
    std::set<Handle> hits(QRect pixels) const;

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
    void updateMesh(const std::shared_ptr<const Model> &model);
};
} // namespace agentcad::occt
