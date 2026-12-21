#pragma once
#include <QPainter>
#include <agentcad/commands/session.h>
#include <agentcad/occt/viewport.h>

namespace agentcad
{
// 一次按下到释放，捕获目标和相机。update 只计算预览，finish 才能产生编辑。
class MoveGesture
{
public:
    /// 根据可移动选集、几何类型和拾取位置创建移动手势。
    /// @param session 当前会话。
    /// @param view 当前相机视口。
    /// @param spatial 是否为三维模式。
    /// @param start 按下时的逻辑像素位置。
    /// @param ratio 设备像素比。
    static std::optional<MoveGesture> begin(const Session &session, const occt::Viewport &view, bool spatial, QPoint start, double ratio);
    /// 以逻辑像素绘制可用于实体移动的世界轴柄。
    /// @param p 画布绘制器。
    /// @param session 提供选集的会话。
    /// @param view 当前相机视口。
    /// @param ratio 设备像素比。
    /// @param cursor 鼠标逻辑像素位置。
    static void paintHandles(QPainter &p, const Session &session, const occt::Viewport &view, double ratio, QPoint cursor);
    /// 按当前手势计算世界位移，供画布预览。
    /// @param view 用于屏幕与世界坐标换算的视口。
    /// @param cursor 鼠标逻辑像素位置。
    void update(const occt::Viewport &view, QPoint cursor);
    /// 绘制当前对象移动的临时轮廓和位移提示。
    /// @param p 画布绘制器。
    /// @param view 用于投影几何的视口。
    /// @param cursor 鼠标逻辑像素位置。
    void paint(QPainter &p, const occt::Viewport &view, QPoint cursor) const;
    /// 在释放时校验仍是同一图纸状态，并把有效移动批量提交。
    /// @param session 写入编辑的会话。
    /// @param view 用于计算最终位移的视口。
    /// @param cursor 释放时的逻辑像素位置。
    void finish(Session &session, const occt::Viewport &view, QPoint cursor);

    /// 判断鼠标位移是否超过拖动阈值并进入有效移动。
    bool moving() const
    {
        return moving_;
    }

private:
    /// 捕获移动手势开始时的图纸状态和相机参数。
    /// @param session 手势开始时的会话。
    /// @param view 用于换算位移的相机视口。
    /// @param start 按下时的逻辑像素位置。
    /// @param ratio 设备像素比。
    MoveGesture(const Session &session, const occt::Viewport &view, QPoint start, double ratio);
    QPoint start_;
    double ratio_;
    std::size_t revision_;
    occt::Framing frame_;
    std::set<Handle> selection_, targets_;
    std::optional<Handle> hit_;
    std::optional<Vector3d> axis_;
    bool moving_ = false;
    bool locked_ = false;
    Vector3d delta_{};
    QPainterPath ghost_;
};
} // namespace agentcad
