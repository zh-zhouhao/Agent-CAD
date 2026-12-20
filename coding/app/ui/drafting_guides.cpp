#include "drafting_guides.h"
#include <QPainter>
#include <cmath>

namespace pythonoda::ui
{
namespace
{
// 优先选择 1、2、5 乘十的整数次幂，缩放时把最小栅格控制在约 18 到 45 个逻辑像素。
double spacing(double scale)
{
    const double base = std::pow(10.0, std::floor(std::log10(18.0 / scale))) * scale;
    return base >= 18 ? base : base * 2 >= 18 ? base * 2 : base * 5 >= 18 ? base * 5 : base * 10;
}

void drawGrid(QPainter &p, QSize size, QPointF origin, double pitch, int alpha)
{
    if (!std::isfinite(pitch) || pitch < 10)
        return;
    p.setPen(QPen(QColor(140, 179, 211, alpha), 0));
    const double left = std::fmod(origin.x(), pitch);
    const double top = std::fmod(origin.y(), pitch);
    for (double x = left; x < size.width(); x += pitch)
        p.drawLine(QPointF(x, 0), QPointF(x, size.height()));
    for (double y = top; y < size.height(); y += pitch)
        p.drawLine(QPointF(0, y), QPointF(size.width(), y));
}
} // namespace

void paintDraftingGuides(QPainter &p, QSize size, QPointF origin, QPointF xAxis, QPointF yAxis)
{
    // 倾斜视角不能套用正交俯视图的坐标尺。只在投影与屏幕方向一致时显示。
    const auto sx = xAxis.x() - origin.x();
    const auto sy = origin.y() - yAxis.y();
    if (!std::isfinite(sx) || !std::isfinite(sy) || sx < 1e-10 || sy < 1e-10 || std::abs(sx - sy) > sx * 1e-6 ||
        std::abs(xAxis.y() - origin.y()) > sx * 1e-6 || std::abs(yAxis.x() - origin.x()) > sy * 1e-6)
        return;

    p.save();
    p.setRenderHint(QPainter::Antialiasing, false);
    // 明亮的 DWG 线条优先，细栅格只提亮背景。所有线都锚定在模型原点。
    p.setCompositionMode(QPainter::CompositionMode_Lighten);
    const auto step = spacing(sx);
    drawGrid(p, size, origin, step, 12);
    drawGrid(p, size, origin, step * 5, 13);
    p.restore();

    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    p.translate(25, size.height() - 25);
    QFont font("Consolas");
    font.setPixelSize(12);
    font.setBold(true);
    p.setFont(font);
    p.setPen(QPen(QColor("#f18980"), 1.5));
    p.drawLine(0, 0, 33, 0);
    p.drawLine(33, 0, 28, -3);
    p.drawLine(33, 0, 28, 3);
    p.drawText(38, 4, "X");
    p.setPen(QPen(QColor("#76d7b3"), 1.5));
    p.drawLine(0, 0, 0, -33);
    p.drawLine(0, -33, -3, -28);
    p.drawLine(0, -33, 3, -28);
    p.drawText(-3, -38, "Y");
    p.setPen(QPen(QColor("#9ab5d1"), 1.25));
    p.setBrush(QColor("#18212d"));
    p.drawRect(QRectF(-3, -3, 6, 6));
    p.restore();
}
} // namespace pythonoda::ui
