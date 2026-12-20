#include "view_cube.h"
#include <cmath>

namespace pythonoda::ui
{
QRect ViewCube::area(QSize canvas)
{
    if (canvas.width() < 350 || canvas.height() < 245)
        return {};
    return {canvas.width() - 136, 8, 128, 158};
}

ViewCube::ViewCube(QSize canvas, ViewAngles angles)
{
    const auto rect = area(canvas);
    if (rect.isEmpty())
        return;

    const QPointF origin(rect.x() + 64, rect.y() + 55);
    const auto eye = angles.eyeDirection();
    const auto up = angles.upDirection();
    // 正交投影到相机的水平、竖直基向量。面心方向与相机同向的三个面可见。
    const QPointF axis[] = {{std::cos(angles.azimuth), -up.x}, {std::sin(angles.azimuth), -up.y}, {0, -up.z}};
    const double direction[] = {eye.x, eye.y, eye.z};
    const char *label[] = {"左", "右", "前", "后", "底", "顶"};
    const char *commands[] = {"VLEFT", "VRIGHT", "VFRONT", "VBACK", "VBOTTOM", "VTOP"};
    const QColor fills[] = {"#25465e", "#325b74", "#44738b"};
    for (int i = 0; i < 3; ++i)
    {
        const auto dot = direction[i];
        if (std::abs(dot) < 1e-8)
            continue;
        const int side = i * 2 + (dot > 0);
        const auto center = origin + axis[i] * (dot > 0 ? 31 : -31);
        const auto u = axis[(i + 1) % 3] * 31, v = axis[(i + 2) % 3] * 31;
        QPolygonF face;
        face << center - u - v << center + u - v << center + u + v << center - u + v;
        faces_.push_back({face, label[side], commands[side], fills[i], std::abs(dot) > 0.34});
    }
    iso_ = QRectF(rect.x() + 7, rect.y() + 112, 58, 24);
    top_ = QRectF(rect.x() + 69, rect.y() + 112, 52, 24);
}

QString ViewCube::commandAt(QPointF point) const
{
    if (iso_.contains(point))
        return "VISO";
    if (top_.contains(point))
        return "VTOP";
    for (const auto &face : faces_)
        if (face.polygon.containsPoint(point, Qt::OddEvenFill))
            return face.command;
    return {};
}

void ViewCube::paint(QPainter &p, QPointF cursor, bool hidden, bool shaded) const
{
    if (faces_.empty())
        return;
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    auto font = p.font();
    font.setPixelSize(13);
    font.setBold(true);
    p.setFont(font);
    for (const auto &face : faces_)
    {
        const bool hover = face.polygon.containsPoint(cursor, Qt::OddEvenFill);
        p.setBrush(hover ? QColor("#087c9d") : face.fill);
        p.setPen(QPen(QColor("#9ac4d6"), 1.2));
        p.drawPolygon(face.polygon);
        if (face.showName)
        {
            p.setPen(QColor("#effaff"));
            p.drawText(face.polygon.boundingRect(), Qt::AlignCenter, face.name);
        }
    }
    font.setPixelSize(12);
    font.setBold(false);
    p.setFont(font);
    auto button = [&](QRectF rect, const QString &name)
    {
        p.setBrush(rect.contains(cursor) ? QColor("#087c9d") : QColor("#21394b"));
        p.setPen(QColor("#59849d"));
        p.drawRoundedRect(rect, 4, 4);
        p.setPen(QColor("#e3f3ff"));
        p.drawText(rect, Qt::AlignCenter, name);
    };
    button(iso_, "等轴测");
    button(top_, "俯视");
    p.setPen(QColor("#afc2d3"));
    p.drawText(iso_.united(top_).translated(0, 23), Qt::AlignCenter, shaded ? "着色" : hidden ? "消隐" : "线框");
    p.restore();
}
} // namespace pythonoda::ui
