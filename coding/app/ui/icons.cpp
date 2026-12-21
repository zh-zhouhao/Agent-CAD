#include "icons.h"
#include <QIconEngine>
#include <QPainter>
#include <QPainterPath>

namespace agentcad::ui
{
namespace
{
// 以 24 个逻辑单位描述轮廓，Qt 请求不同 DPI 或按钮尺寸时重新栅格化，避免使用系统图标字体。
/// 在统一的逻辑坐标系中绘制指定图标。
/// @param p 图标绘制器。
/// @param glyph 要绘制的图案。
/// @param active 是否以激活颜色绘制。
void drawGlyph(QPainter &p, Glyph glyph, bool active)
{
    const QColor ink(active ? "#ffffff" : "#d3dfed");
    const QColor blue(active ? "#8ee8ff" : "#67c4ff");
    const QColor green("#64dfbc");
    const QColor amber("#ffcb75");
    // 设置图标描边的颜色、线宽及圆角样式。
    // 参数 color 为描边颜色。
    auto pen = [&](QColor color) { p.setPen(QPen(color, 1.65, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin)); };
    // 用当前画笔绘制图标中的一条线。
    // 参数 x 为起点横坐标，y 为起点纵坐标，endX 为终点横坐标，endY 为终点纵坐标。
    auto line = [&](int x, int y, int endX, int endY) { p.drawLine(x, y, endX, endY); };
    // 按顶点顺序绘制图标折线。
    // 参数 points 为折线顶点列表。
    auto path = [&](std::initializer_list<QPoint> points) { p.drawPolyline(points.begin(), static_cast<int>(points.size())); };
    // 绘制带固定圆角的图标矩形。
    // 参数 x 为左上角横坐标，y 为左上角纵坐标，w 为矩形宽度，h 为矩形高度。
    auto box = [&](int x, int y, int w, int h) { p.drawRoundedRect(QRectF(x, y, w, h), 1, 1); };
    // 以纯色填充图标多边形，绘制后恢复画笔状态。
    // 参数 color 为填充颜色，points 为多边形顶点列表。
    auto fill = [&](QColor color, std::initializer_list<QPoint> points)
    {
        p.save();
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawPolygon(points.begin(), static_cast<int>(points.size()));
        p.restore();
    };
    pen(ink);
    switch (glyph)
    {
    case Glyph::Brand:
        fill("#77e1ff", {{1, 7}, {12, 1}, {23, 7}, {12, 13}});
        fill("#368cff", {{1, 9}, {11, 15}, {11, 23}, {1, 17}});
        fill("#54b9ff", {{13, 15}, {23, 9}, {23, 17}, {13, 23}});
        fill("#21334d", {{8, 7}, {12, 5}, {16, 7}, {12, 9}});
        break;
    case Glyph::New:
    case Glyph::Document:
        path({{13, 21}, {4, 21}, {4, 3}, {14, 3}, {19, 8}, {19, 12}});
        path({{13, 3}, {13, 9}, {19, 9}});
        pen(blue);
        if (glyph == Glyph::New)
        {
            line(14, 17, 22, 17);
            line(18, 13, 18, 21);
        }
        else
        {
            path({{13, 21}, {19, 21}, {19, 12}});
            path({{7, 17}, {11, 12}, {15, 17}, {7, 17}});
        }
        break;
    case Glyph::Open:
        pen(amber);
        path({{2, 19}, {2, 5}, {9, 5}, {11, 8}, {20, 8}, {20, 11}});
        fill("#6a5535", {{2, 19}, {5, 11}, {22, 11}, {19, 19}});
        path({{2, 19}, {5, 11}, {22, 11}, {19, 19}, {2, 19}});
        break;
    case Glyph::Save:
        pen(blue);
        path({{3, 3}, {17, 3}, {21, 7}, {21, 21}, {3, 21}, {3, 3}});
        path({{7, 3}, {7, 9}, {16, 9}, {16, 3}});
        pen(ink);
        path({{7, 20}, {7, 14}, {17, 14}, {17, 20}});
        line(13, 5, 13, 7);
        break;
    case Glyph::Copy:
        path({{6, 16}, {3, 16}, {3, 3}, {15, 3}, {15, 6}});
        pen(blue);
        box(8, 8, 13, 13);
        pen(ink);
        line(11, 12, 17, 12);
        line(11, 16, 15, 16);
        break;
    case Glyph::Undo:
    case Glyph::Redo:
    {
        if (glyph == Glyph::Redo)
        {
            p.translate(24, 0);
            p.scale(-1, 1);
        }
        QPainterPath curve(QPointF(3, 10));
        curve.lineTo(12, 10);
        curve.cubicTo(19, 10, 21, 14, 21, 19);
        p.drawPath(curve);
        pen(blue);
        path({{9, 4}, {3, 10}, {9, 16}});
        break;
    }
    case Glyph::Select:
        fill("#558ec2", {{4, 3}, {20, 12}, {13, 13}, {17, 20}, {14, 22}, {10, 15}, {5, 20}});
        path({{4, 3}, {20, 12}, {13, 13}, {17, 20}, {14, 22}, {10, 15}, {5, 20}, {4, 3}});
        break;
    case Glyph::Dimension:
        line(3, 5, 3, 20);
        line(21, 5, 21, 20);
        pen(blue);
        line(3, 11, 21, 11);
        path({{7, 8}, {3, 11}, {7, 14}});
        path({{17, 8}, {21, 11}, {17, 14}});
        break;
    case Glyph::Text:
        path({{4, 8}, {4, 4}, {20, 4}, {20, 8}});
        line(12, 4, 12, 20);
        pen(blue);
        line(8, 20, 16, 20);
        break;
    case Glyph::Cylinder:
        line(4, 6, 4, 18);
        line(20, 6, 20, 18);
        p.drawArc(QRectF(4, 14, 16, 8), 180 * 16, 180 * 16);
        pen(blue);
        p.drawEllipse(QRectF(4, 2, 16, 8));
        break;
    case Glyph::Sphere:
        p.drawEllipse(QRectF(2, 2, 20, 20));
        pen(blue);
        p.drawEllipse(QRectF(2, 8, 20, 8));
        p.drawEllipse(QRectF(8, 2, 8, 20));
        break;
    case Glyph::Extrude:
        path({{3, 13}, {12, 9}, {21, 13}, {12, 17}, {3, 13}, {3, 17}, {12, 21}, {21, 17}, {21, 13}});
        pen(blue);
        line(12, 12, 12, 2);
        path({{8, 6}, {12, 2}, {16, 6}});
        break;
    case Glyph::Block:
        path({{3, 7}, {12, 2}, {21, 7}, {21, 17}, {12, 22}, {3, 17}, {3, 7}, {12, 12}, {21, 7}});
        pen(blue);
        line(12, 12, 12, 22);
        break;
    case Glyph::Array:
        for (int x : {3, 10, 17})
            for (int y : {3, 10, 17})
            {
                pen(x == 3 && y == 17 ? amber : blue);
                box(x, y, 4, 4);
            }
        break;
    case Glyph::Mirror:
        path({{3, 18}, {9, 6}, {9, 18}, {3, 18}});
        pen(blue);
        path({{21, 18}, {15, 6}, {15, 18}, {21, 18}});
        pen(amber);
        line(12, 2, 12, 22);
        break;
    case Glyph::Extend:
        line(20, 3, 20, 21);
        line(3, 12, 9, 12);
        pen(green);
        line(10, 12, 20, 12);
        path({{15, 8}, {19, 12}, {15, 16}});
        break;
    case Glyph::Fillet:
        line(4, 21, 4, 13);
        line(13, 4, 21, 4);
        pen(green);
        p.drawArc(QRectF(4, 4, 18, 18), 90 * 16, 90 * 16);
        break;
    case Glyph::Line:
        line(5, 19, 19, 5);
        pen(blue);
        p.setBrush(QColor("#234867"));
        box(3, 17, 4, 4);
        box(17, 3, 4, 4);
        break;
    case Glyph::Circle:
        p.drawEllipse(QPoint(12, 12), 9, 9);
        pen(blue);
        line(12, 12, 18, 6);
        line(10, 12, 14, 12);
        line(12, 10, 12, 14);
        break;
    case Glyph::Polyline:
        path({{3, 18}, {9, 5}, {15, 15}, {21, 6}});
        pen(blue);
        for (auto point : {QPoint(3, 18), QPoint(9, 5), QPoint(15, 15), QPoint(21, 6)})
            box(point.x() - 1, point.y() - 1, 2, 2);
        break;
    case Glyph::Arc:
        p.drawArc(QRect(3, 6, 18, 18), 0, 180 * 16);
        pen(blue);
        box(2, 14, 2, 2);
        box(11, 5, 2, 2);
        box(20, 14, 2, 2);
        break;
    case Glyph::Rectangle:
        box(3, 5, 18, 14);
        pen(blue);
        box(2, 4, 3, 3);
        box(19, 17, 3, 3);
        break;
    case Glyph::Duplicate:
        box(3, 10, 11, 11);
        pen(blue);
        box(10, 3, 11, 11);
        break;
    case Glyph::Rotate:
        p.drawArc(QRect(4, 4, 16, 16), -50 * 16, 290 * 16);
        pen(blue);
        path({{3, 17}, {8, 19}, {9, 14}});
        p.drawEllipse(QPoint(12, 12), 2, 2);
        break;
    case Glyph::Offset:
        path({{3, 15}, {3, 4}, {16, 4}});
        pen(blue);
        path({{8, 21}, {8, 9}, {21, 9}});
        break;
    case Glyph::Trim:
        line(7, 3, 7, 21);
        line(17, 3, 17, 21);
        pen(blue);
        line(2, 12, 7, 12);
        line(17, 12, 22, 12);
        pen(amber);
        line(10, 10, 14, 14);
        line(14, 10, 10, 14);
        break;
    case Glyph::Ortho:
        path({{4, 3}, {4, 20}, {21, 20}});
        pen(blue);
        path({{4, 12}, {12, 12}, {12, 20}});
        break;
    case Glyph::Move:
        line(12, 2, 12, 22);
        line(2, 12, 22, 12);
        pen(blue);
        path({{9, 5}, {12, 2}, {15, 5}});
        path({{9, 19}, {12, 22}, {15, 19}});
        path({{5, 9}, {2, 12}, {5, 15}});
        path({{19, 9}, {22, 12}, {19, 15}});
        break;
    case Glyph::Erase:
        path({{5, 6}, {6, 21}, {18, 21}, {19, 6}});
        line(10, 10, 10, 17);
        line(14, 10, 14, 17);
        pen(QColor("#ff938a"));
        line(3, 6, 21, 6);
        path({{9, 5}, {9, 3}, {15, 3}, {15, 5}});
        break;
    case Glyph::Zoom:
        for (int i = 0; i < 4; ++i)
        {
            path({{3, 9}, {3, 3}, {9, 3}});
            p.translate(24, 0);
            p.rotate(90);
        }
        pen(blue);
        box(8, 9, 8, 6);
        break;
    case Glyph::Grid:
        box(3, 3, 18, 18);
        for (int k : {9, 15})
        {
            line(k, 3, k, 21);
            line(3, k, 21, k);
        }
        break;
    case Glyph::Snap:
        path({{4, 5}, {4, 14}, {8, 19}, {16, 19}, {20, 14}, {20, 5}, {15, 5}, {15, 13}, {13, 15}, {11, 15}, {9, 13}, {9, 5}, {4, 5}});
        pen(blue);
        line(4, 9, 9, 9);
        line(15, 9, 20, 9);
        break;
    case Glyph::Record:
        p.drawEllipse(QPoint(12, 12), 9, 9);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#ff767e"));
        p.drawEllipse(QPoint(12, 12), 5, 5);
        break;
    case Glyph::Run:
        path({{11, 3}, {4, 3}, {4, 21}, {11, 21}});
        line(8, 8, 11, 8);
        line(8, 12, 10, 12);
        line(8, 16, 10, 16);
        fill(green, {{14, 6}, {23, 12}, {14, 18}});
        break;
    case Glyph::Plugin:
        pen(blue);
        box(3, 3, 7, 7);
        box(3, 14, 7, 7);
        box(14, 14, 7, 7);
        pen(ink);
        line(14, 6, 21, 6);
        line(17, 3, 17, 10);
        break;
    case Glyph::Help:
        p.drawEllipse(QPoint(12, 12), 9, 9);
        pen(blue);
        p.drawArc(QRect(9, 6, 6, 6), -90 * 16, 270 * 16);
        line(12, 12, 12, 14);
        line(12, 17, 12, 18);
        break;
    case Glyph::Layers:
    case Glyph::Layer:
        pen(blue);
        path({{2, 8}, {12, 3}, {22, 8}, {12, 13}, {2, 8}});
        pen(ink);
        path({{2, 13}, {12, 18}, {22, 13}});
        if (glyph == Glyph::Layers)
            path({{2, 17}, {12, 22}, {22, 17}});
        break;
    case Glyph::Properties:
        for (int y : {5, 12, 19})
        {
            const int x = y == 12 ? 16 : 8;
            pen(ink);
            line(3, y, x - 2, y);
            line(x + 2, y, 21, y);
            pen(blue);
            p.drawEllipse(QPoint(x, y), 2, 2);
        }
        break;
    case Glyph::Assistant:
        pen(blue);
        path({{10, 3}, {12, 10}, {19, 12}, {12, 14}, {10, 21}, {8, 14}, {2, 12}, {8, 10}, {10, 3}});
        pen(green);
        line(19, 2, 19, 8);
        line(16, 5, 22, 5);
        break;
    case Glyph::PythonConsole:
        pen(blue);
        box(2, 3, 20, 18);
        line(2, 7, 22, 7);
        pen(green);
        path({{6, 11}, {9, 14}, {6, 17}});
        path({{11, 11}, {14, 14}, {11, 17}});
        pen(amber);
        line(16, 17, 19, 17);
        break;
    case Glyph::Console:
        pen(blue);
        path({{4, 5}, {11, 12}, {4, 19}});
        pen(ink);
        line(12, 19, 21, 19);
        break;
    case Glyph::Search:
        p.drawEllipse(QPoint(10, 10), 6, 6);
        line(15, 15, 21, 21);
        break;
    case Glyph::Add:
        pen(blue);
        line(4, 12, 20, 12);
        line(12, 4, 12, 20);
        break;
    case Glyph::Assign:
        path({{3, 4}, {3, 12}, {19, 12}});
        pen(blue);
        path({{14, 7}, {19, 12}, {14, 17}});
        break;
    case Glyph::Visible:
    case Glyph::Hidden:
    {
        QPainterPath eye(QPointF(2, 12));
        eye.quadTo(12, -2, 22, 12);
        eye.quadTo(12, 26, 2, 12);
        p.drawPath(eye);
        p.drawEllipse(QPoint(12, 12), 3, 3);
        if (glyph == Glyph::Hidden)
        {
            pen(amber);
            line(3, 3, 21, 21);
        }
        break;
    }
    case Glyph::Lock:
    case Glyph::Unlock:
        if (glyph == Glyph::Lock)
            pen(amber);
        box(5, 10, 14, 11);
        line(12, 14, 12, 17);
        p.drawArc(QRect(8, 2, 8, 9), 0, 180 * 16);
        line(8, 6, 8, 10);
        if (glyph == Glyph::Lock)
            line(16, 6, 16, 10);
        break;
    case Glyph::Edit:
        pen(green);
        path({{4, 20}, {5, 15}, {17, 3}, {21, 7}, {9, 19}, {4, 20}});
        line(14, 6, 18, 10);
        break;
    case Glyph::Float:
        box(4, 8, 12, 12);
        path({{8, 8}, {8, 4}, {20, 4}, {20, 16}, {16, 16}});
        break;
    case Glyph::Close:
        line(5, 5, 19, 19);
        line(5, 19, 19, 5);
        break;
    case Glyph::Menu:
        path({{5, 9}, {12, 16}, {19, 9}});
        break;
    case Glyph::Layout:
        box(2, 4, 20, 16);
        line(15, 4, 15, 20);
        line(2, 15, 15, 15);
        line(15, 11, 22, 11);
        break;
    }
}

class GlyphEngine final : public QIconEngine
{
public:
    /// 创建绘制指定图案的 Qt 图标引擎。
    /// @param value 图案标识。
    explicit GlyphEngine(Glyph value) : glyph_(value)
    {
    }

    /// 复制当前图标引擎，以便 Qt 共享和复制图标。
    QIconEngine *clone() const override
    {
        return new GlyphEngine(glyph_);
    }

    /// 把选定图案缩放并绘制到 Qt 要求的矩形中。
    /// @param p 图标绘制器。
    /// @param rect 目标矩形。
    /// @param mode Qt 指定的图标显示模式。
    /// @param state Qt 指定的开关状态。
    void paint(QPainter *p, const QRect &rect, QIcon::Mode mode, QIcon::State state) override
    {
        p->save();
        const auto size = qMin(rect.width(), rect.height());
        p->translate(rect.x() + (rect.width() - size) * 0.5, rect.y() + (rect.height() - size) * 0.5);
        p->scale(size / 24.0, size / 24.0);
        p->setRenderHint(QPainter::Antialiasing);
        if (mode == QIcon::Disabled)
            p->setOpacity(0.42);
        drawGlyph(*p, glyph_, state == QIcon::On);
        p->restore();
    }

    /// 把当前图案渲染为指定尺寸的像素图。
    /// @param size 目标像素图尺寸。
    /// @param mode Qt 指定的图标显示模式。
    /// @param state Qt 指定的开关状态。
    QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override
    {
        QPixmap image(size);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        paint(&painter, image.rect(), mode, state);
        return image;
    }

private:
    Glyph glyph_;
};
} // namespace

/// 用对应的图标引擎构造 Qt 图标。
/// @param glyph 图案标识。
QIcon icon(Glyph glyph)
{
    return QIcon(new GlyphEngine(glyph));
}
} // namespace agentcad::ui
