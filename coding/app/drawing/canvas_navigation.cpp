#include "drawing/canvas.h"
#include "ui/view_bar.h"
#include <QApplication>
#include <algorithm>

namespace agentcad
{
/// 将相机模式、显示样式和画布宽度同步给视图栏。
void Canvas::syncViewBar()
{
    viewBar_->sync(spatial_, shaded_, hidden_, !view.hiddenObjects().empty(), width() - 18);
}

/// 把当前朝向和显示模式应用到内核视口。
/// @param fit 是否重新计算全图取景。
void Canvas::applyCamera(bool fit)
{
    view.setShaded(shaded_);
    view.orient(angles_, hidden_);
    syncViewBar();
    refresh(fit);
}

/// 切换二维与三维画布模式，并处理各自的相机取景。
/// @param spatial 是否切换到三维。
/// @param fit 是否执行全图取景。
/// @param preset 可选的目标相机预设。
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
    if (measurement_)
    {
        measurement_.reset();
        if (changed)
            changed();
    }
    // 切回二维时同步恢复屏幕可见性，确保绘图捕捉和实体显示一致。
    if (!spatial_)
        view.setHiddenObjects({});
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

/// 进入适合查看新实体的三维模式。
/// @param preset 可选的相机朝向。
void Canvas::showSolids(std::optional<ViewAngles> preset)
{
    cancelPreview();
    switchMode(true, true, preset);
}

/// 应用给定的标准视图朝向。
/// @param angles 目标相机方向。
void Canvas::setView(ViewAngles angles)
{
    cancelPreview();
    // VTOP 是相机预设，只有显式切模式或激活二维工具才离开三维工作区。
    switchMode(spatial_ || angles.azimuth != 0 || angles.elevation != pi / 2, true, angles);
}

Canvas::ObjectView Canvas::planObjectView(const QStringList &commands, bool spatial) const
{
    ObjectView plan{view.hiddenObjects()};
    const auto &ids = session.selection();
    for (const auto &token : commands)
    {
        if (token == "ZOOM_EXTENTS" || token == "SHOWALL")
        {
            if (token == "SHOWALL")
                plan.excluded.clear();
            plan.zoom = ObjectView::Zoom::All;
            continue;
        }
        if (token != "ZOOM_SELECTION" && token != "ISOLATEOBJECTS" && token != "HIDEOBJECTS")
            throw std::invalid_argument("未知视图命令");
        if (ids.empty() || std::any_of(ids.begin(), ids.end(), [&](Handle id) { return plan.excluded.count(id); }))
            throw std::invalid_argument("请先在画布上选择可见对象");
        if (token == "ZOOM_SELECTION")
        {
            plan.zoom = ObjectView::Zoom::Selection;
            continue;
        }
        if (!spatial)
            throw std::invalid_argument("请切换到三维建模后再隔离或隐藏对象");
        if (token == "HIDEOBJECTS")
        {
            plan.excluded.insert(ids.begin(), ids.end());
            plan.zoom = ObjectView::Zoom::Keep;
        }
        else
        {
            // 仅隐藏此刻已有的其他对象，后续创建的建模结果仍可见。
            for (const auto &[id, entity] : session.model().entities)
                if (!ids.count(id) && session.model().visible(id))
                    plan.excluded.insert(id);
            plan.zoom = ObjectView::Zoom::Selection;
        }
    }
    return plan;
}

void Canvas::applyObjectView(ObjectView plan)
{
    cancelPreview();
    view.setHiddenObjects(std::move(plan.excluded));
    const auto &excluded = view.hiddenObjects();
    // 隐藏后清除选集，避免下一条移动或删除命令误改不可见对象。
    if (!session.selection().empty() && excluded.count(*session.selection().begin()))
        session.select({}, false, false);
    syncViewBar();
    if (changed)
        changed();
    if (plan.zoom == ObjectView::Zoom::Selection)
        view.fitSelection(session.selection());
    refresh(plan.zoom == ObjectView::Zoom::All);
}

/// 处理视图、工作模式与显示样式相关的命令。
/// @param token 已转为大写的命令文本。
bool Canvas::viewCommand(const QString &token)
{
    if (token == "ZOOM_SELECTION" || token == "ISOLATEOBJECTS" || token == "HIDEOBJECTS" || token == "SHOWALL")
    {
        applyObjectView(planObjectView({token}, spatial_));
        return true;
    }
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

/// 根据指针相对按下点的位移更新环绕预览。
/// @param position 鼠标当前位置的逻辑像素。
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
            gesture.frame = view.framing();
            gesture.enteredSpace = true;
        }
        // 只在手势开始时读取选集。零件偏离画面中心时，固定其中心的屏幕位置。
        std::optional<Bounds3d> bounds;
        for (auto id : session.selection())
        {
            const auto *solid = std::get_if<SolidInfo>(&session.model().entities.at(id).geometry);
            if (!solid || !solid->extents)
                continue;
            if (bounds)
                bounds->include(*solid->extents);
            else
                bounds = solid->extents;
        }
        // 连续查询局部几何时，固定实际命中点。退出查询后恢复围绕选集中心旋转。
        const auto *hit = std::get_if<occt::TopologyHit>(measurement());
        if (inspectionKind_ && hit)
            gesture.pivot = hit->point;
        else if (bounds)
            gesture.pivot = bounds->center();
        if (gesture.pivot)
            gesture.anchor = view.project(*gesture.pivot);
        gesture.moved = true;
        setCursor(Qt::ClosedHandCursor);
    }
    // 以按下时的方向累计整段位移，避免丢帧及接近极点时逐帧夹角产生漂移。
    angles_ = gesture.original.orbit(-delta.x() * .008, -delta.y() * .008);
    if (gesture.pivot)
        view.restore(gesture.frame);
    view.orient(angles_, hidden_);
    if (gesture.pivot)
        view.pan(gesture.anchor - view.project(*gesture.pivot));
    // 只在绘制事件消费最新角度，让 Qt 合并高频鼠标消息。释放时丢弃待绘制的预览帧。
    gesture.pendingFrame = true;
    update();
}

/// 清除平移、框选、移动或环绕手势并恢复必要的视口状态。
void Canvas::cancelGesture()
{
    move_.reset();
    box_.reset();
    pan_.reset();
    if (orbit_ && orbit_->moved)
    {
        angles_ = orbit_->original;
        view.restore(orbit_->frame);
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
