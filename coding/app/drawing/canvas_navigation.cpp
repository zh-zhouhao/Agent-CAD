#include "drawing/canvas.h"
#include "ui/view_bar.h"
#include "ui/view_cube.h"
#include <QApplication>

namespace agentcad
{
void Canvas::syncViewBar()
{
    const auto cube = ui::ViewCube::area(size());
    viewBar_->sync(spatial_, shaded_, hidden_, (cube.isEmpty() ? width() : cube.left()) - 18);
}

void Canvas::applyCamera(bool fit)
{
    view.setShaded(shaded_);
    view.orient(angles_, hidden_);
    syncViewBar();
    refresh(fit);
}

void Canvas::switchMode(bool spatial, bool fit, std::optional<ViewAngles> preset)
{
    if (spatial == spatial_)
    {
        if (preset)
        {
            angles_ = *preset;
            applyCamera(fit);
        }
        else if (fit)
            refresh(true);
        return;
    }
    // 两个取景都附着在当前图纸上。切换只替换相机，选择集、撤销和录制保持原样。
    auto &current = spatial_ ? spaceCamera_ : planCamera_;
    current = Camera{view.framing(), angles_, hidden_, shaded_};
    spatial_ = spatial;
    const auto &saved = spatial_ ? spaceCamera_ : planCamera_;
    if (saved)
    {
        view.restore(saved->frame);
        angles_ = saved->angles;
        hidden_ = saved->hidden;
        shaded_ = saved->shaded;
    }
    else
    {
        angles_ = spatial_ ? ViewAngles::isometric() : ViewAngles{};
        hidden_ = shaded_ = spatial_;
    }
    if (preset)
        angles_ = *preset;
    applyCamera(fit || !saved);
    if (toolChanged)
        toolChanged();
}

void Canvas::showSolids(std::optional<ViewAngles> preset)
{
    cancelPreview();
    switchMode(true, true, preset);
}

void Canvas::setView(ViewAngles angles)
{
    cancelPreview();
    // VTOP 是相机预设，只有显式切模式或激活二维工具才离开三维工作区。
    switchMode(spatial_ || angles.azimuth != 0 || angles.elevation != pi / 2, true, angles);
}

bool Canvas::viewCommand(const QString &token)
{
    if (token == "MODE2D" || token == "MODE3D")
    {
        cancelPreview();
        const bool sameMode = spatial_ == (token == "MODE3D");
        switchMode(token == "MODE3D");
        if (sameMode && toolChanged)
            toolChanged();
        prompt();
        return true;
    }
    if (auto angles = input::viewPreset(token))
    {
        setView(*angles);
        return true;
    }
    if (token != "SHADE" && token != "HIDE" && token != "WIREFRAME")
        return false;
    cancelPreview();
    if (!spatial_ && token != "WIREFRAME")
        switchMode(true);
    shaded_ = token == "SHADE";
    hidden_ = token != "WIREFRAME";
    applyCamera(false);
    return true;
}

bool Canvas::showViewCube() const
{
    return !drawingTool() && (spatial_ || visibleSolid_);
}

void Canvas::updateOrbit(QPoint position)
{
    auto &gesture = *orbit_;
    const auto delta = position - gesture.start;
    if (!gesture.moved && delta.manhattanLength() < QApplication::startDragDistance())
        return;
    if (!gesture.moved)
    {
        if (!spatial_)
        {
            switchMode(true);
            gesture.original = angles_;
            gesture.enteredSpace = true;
        }
        gesture.moved = true;
        setCursor(Qt::ClosedHandCursor);
    }
    // 以按下时的方向累计整段位移，避免丢帧及接近极点时逐帧夹角产生漂移。
    angles_ = gesture.original.orbit(-delta.x() * .008, -delta.y() * .008);
    view.orient(angles_, hidden_);
    // 只在绘制事件消费最新角度，让 Qt 合并高频鼠标消息。释放时丢弃待绘制的预览帧。
    gesture.pendingFrame = true;
    update();
}

void Canvas::cancelGesture()
{
    move_.reset();
    box_.reset();
    pan_.reset();
    if (orbit_ && orbit_->moved)
    {
        angles_ = orbit_->original;
        view.orient(angles_, hidden_);
        if (orbit_->enteredSpace)
            switchMode(false);
        else
            refresh();
    }
    orbit_.reset();
    setCursor(Qt::CrossCursor);
    update();
}
} // namespace agentcad
