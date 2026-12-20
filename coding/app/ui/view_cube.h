#pragma once
#include <QPainter>
#include <pythonoda/core/spatial.h>
#include <vector>

namespace pythonoda::ui
{
// 投影和命中共用逻辑像素坐标。只有画布向内核请求渲染时才需要乘设备像素比。
class ViewCube
{
public:
    ViewCube(QSize canvas, ViewAngles angles);
    QString commandAt(QPointF point) const;
    void paint(QPainter &painter, QPointF cursor, bool hidden, bool shaded = false) const;
    static QRect area(QSize canvas);

private:
    struct Face
    {
        QPolygonF polygon;
        QString name, command;
        QColor fill;
        bool showName;
    };

    std::vector<Face> faces_;
    QRectF iso_, top_;
};
} // namespace pythonoda::ui
