#pragma once
#include <QPainter>
#include <agentcad/core/spatial.h>
#include <vector>

namespace agentcad::ui
{
// 投影和命中共用逻辑像素坐标。只有画布向内核请求渲染时才需要乘设备像素比。
class ViewCube
{
public:
    /// 根据相机朝向生成视图立方体可见面及命令区域。
    /// @param canvas 画布逻辑尺寸。
    /// @param angles 当前相机朝向。
    ViewCube(QSize canvas, ViewAngles angles);
    /// 将立方体或快捷按钮命中的位置转换为标准视图命令。
    /// @param point 画布中的逻辑像素位置。
    QString commandAt(QPointF point) const;
    /// 绘制相机朝向对应的视图立方体及悬停样式。
    /// @param painter 画布绘制器。
    /// @param cursor 鼠标逻辑像素位置。
    void paint(QPainter &painter, QPointF cursor) const;
    /// 计算视图立方体在画布角落的交互区域。
    /// @param canvas 画布逻辑尺寸。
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
} // namespace agentcad::ui
