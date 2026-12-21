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
    static std::optional<MoveGesture> begin(const Session &session, const occt::Viewport &view, bool spatial, QPoint start, double ratio);
    static void paintHandles(QPainter &p, const Session &session, const occt::Viewport &view, double ratio, QPoint cursor);
    void update(const occt::Viewport &view, QPoint cursor);
    void paint(QPainter &p, const occt::Viewport &view, QPoint cursor) const;
    void finish(Session &session, const occt::Viewport &view, QPoint cursor);

    bool moving() const
    {
        return moving_;
    }

private:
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
