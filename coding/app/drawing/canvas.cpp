#include "drawing/canvas.h"
#include "ui/drafting_guides.h"
#include "ui/spatial_overlay.h"
#include "ui/view_cube.h"
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#include <pythonoda/commands/drafting.h>

namespace pythonoda
{
Canvas::Canvas(std::unique_ptr<oda::Drawing> drawing, QString name, bool recovered)
    : session(std::move(drawing), recovered), view(session.drawing()), title(std::move(name))
{
    // 新图保持俯视。含三维实体的图纸默认从等轴测方向观察。
    for (const auto &[id, item] : session.model().entities)
        if (std::holds_alternative<SolidInfo>(item.geometry) && session.model().visible(id))
        {
            angles_ = ViewAngles::isometric();
#ifdef AGENT_OCCT
            // 旋转和点选默认使用带深度的实体表面。二维工具仍会切换到俯视线框。
            hidden_ = shaded_ = true;
            view.setShaded(true);
#endif
            break;
        }
    setMinimumSize(250, 180);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setCursor(Qt::CrossCursor);
    // 合并高频的鼠标事件。曲线协议和绘图数据库只能在 UI 线程调用。
    previewTimer_.setSingleShot(true);
    previewTimer_.setInterval(35);
    connect(&previewTimer_, &QTimer::timeout, this, &Canvas::updateCurvePreview);
}

void Canvas::report(const std::exception &error)
{
    if (note)
        note(QString::fromUtf8(error.what()));
}

void Canvas::activate(Tool tool)
{
    cancelPreview();
    const auto &selection = session.selection();
    if ((tool == Tool::Copy || tool == Tool::Rotate || tool == Tool::Trim || tool == Tool::Mirror || tool == Tool::Extend || tool == Tool::Block ||
         tool == Tool::Polar) &&
        selection.empty())
        throw std::invalid_argument(tool == Tool::Trim ? "请先选择修剪边界" : tool == Tool::Extend ? "请先选择延伸边界" : "请先选择要编辑的对象");
    if (tool == Tool::Offset && selection.size() != 1)
        throw std::invalid_argument("请先选择一条要偏移的曲线");
    if ((tool == Tool::DimRadius || tool == Tool::DimDiameter) &&
        (selection.size() != 1 || !std::holds_alternative<Circle>(session.model().entities.at(*selection.begin()).geometry) ||
         !session.model().entities.at(*selection.begin()).planar()))
        throw std::invalid_argument("请先选择一个平面圆");
    // 现有交互工具的捕捉与预览均在 XY 平面完成。切回俯视后才接收绘图点。
    if (tool != Tool::Select && (!topView() || hidden_))
        setView({});
    tool_ = tool;
    if (toolChanged)
        toolChanged();
    setFocus();
    prompt();
    update();
}

void Canvas::prompt()
{
    if (!note)
        return;
    const bool first = points_.empty();
    switch (tool_)
    {
    case Tool::Select:
        note("选择实体或拖动框选，Shift 加选，Ctrl 移除");
        break;
    case Tool::Line:
        note(first ? "指定直线起点或输入 x,y" : "指定直线终点或输入 x,y");
        break;
    case Tool::Circle:
        note(first ? "指定圆心或输入 x,y" : "指定圆周点或输入半径");
        break;
    case Tool::Polyline:
        note(first ? "指定多段线起点" : "指定下一点，Enter 完成，C 或点首点闭合，U 撤回上一点，Esc 取消");
        break;
    case Tool::Arc:
        note(first ? "指定圆弧起点" : points_.size() == 1 ? "指定圆弧经过点" : "指定圆弧终点");
        break;
    case Tool::Rectangle:
        note(first ? "指定矩形第一个角点" : "指定矩形对角点");
        break;
    case Tool::Copy:
        note(first ? "指定复制基点" : "指定基点的目标位置");
        break;
    case Tool::Rotate:
        note(first ? "指定旋转基点" : "输入角度（度）或指定方向，以 X 正向为 0°，逆时针为正");
        break;
    case Tool::Offset:
        note(offset_ ? "点选偏移方向一侧" : "输入正的偏移距离后按 Enter");
        break;
    case Tool::Mirror:
        note(first ? "指定镜像轴第一点，保留原件" : "指定镜像轴第二点");
        break;
    case Tool::Extend:
        note("已选择边界，点击待延伸直线靠近目标的一端");
        break;
    case Tool::Fillet:
        note(!filletRadius_ ? "输入圆角半径，0 表示尖角" : first ? "点击第一条直线要保留的一侧" : "点击第二条直线要保留的一侧");
        break;
    case Tool::DimHorizontal:
    case Tool::DimVertical:
    case Tool::DimAligned:
        note(first ? "指定第一条尺寸界线原点" : points_.size() == 1 ? "指定第二条尺寸界线原点" : "指定尺寸线位置");
        break;
    case Tool::DimRadius:
    case Tool::DimDiameter:
        note("指定圆尺寸的方向和引线长度");
        break;
    case Tool::Text:
        note("指定单行文字插入点");
        break;
    case Tool::Block:
        note("指定块基点，保留源对象");
        break;
    case Tool::Insert:
        note("指定块参照插入点");
        break;
    case Tool::Polar:
        note("指定环形阵列中心");
        break;
    case Tool::Trim:
        note("点选需要剪掉的区段，红色移除、绿色保留，避开交点");
        break;
    }
}

void Canvas::setOrtho(bool enabled)
{
    ortho_ = enabled;
    preview_.reset();
    hit_.reset();
    update();
}

void Canvas::setSnapping(bool enabled)
{
    snapping_ = enabled;
    preview_.reset();
    hit_.reset();
    update();
}

void Canvas::cancelPreview()
{
    clearCurvePreview();
    points_.clear();
    offset_.reset();
    filletFirst_.reset();
    filletRadius_.reset();
    preview_.reset();
    hit_.reset();
    box_.reset();
    pan_.reset();
    orbiting_ = false;
    pressedView_.clear();
    const bool notify = drawingTool();
    tool_ = Tool::Select;
    if (notify && toolChanged)
        toolChanged();
    update();
}

void Canvas::hideEvent(QHideEvent *event)
{
    cancelPreview();
    QWidget::hideEvent(event);
}

void Canvas::leaveEvent(QEvent *event)
{
    cursor_ = {-1, -1};
    hit_.reset();
    update();
    clearCurvePreview();
    preview_.reset();
    QWidget::leaveEvent(event);
}

Point3d Canvas::pickPoint(QPointF pixel)
{
    hit_.reset();
    const auto ratio = devicePixelRatioF();
    const auto pos = view.onPlane(pixel * ratio);
    // 侧点和修剪点表达用户点击的区域，吸到边界上反而丢失方向。
    if (!drawingTool() || tool_ == Tool::Offset || tool_ == Tool::Trim || tool_ == Tool::Extend || tool_ == Tool::Fillet ||
        tool_ == Tool::DimRadius || tool_ == Tool::DimDiameter || pan_)
        return pos;
    std::optional<Point3d> base;
    if (!points_.empty())
        base = points_.back();
    if (snapping_)
    {
        // 索引按模型坐标保存。缩放、平移和切换 DPI 时仅需更新公差。
        if (!snapIndex_ || snapRevision_ != session.revision())
        {
            snapIndex_.emplace(session.model());
            snapRevision_ = session.revision();
        }
        const auto tolerance = snapTolerance(view, pixel, ratio);
        hit_ = snapIndex_->nearest(pos, tolerance, base);
        if (tool_ == Tool::Polyline && points_.size() >= 3)
        {
            // 未提交的首点还不在数据库内，允许鼠标捕捉首点直接闭合。
            auto distance = [&](Point3d p) { return std::hypot(p.x - pos.x, p.y - pos.y); };
            const auto first = distance(points_.front());
            if (first <= tolerance && (!hit_ || first <= distance(hit_->point)))
                hit_ = SnapHit{points_.front(), SnapKind::Endpoint};
        }
        if (hit_)
            return hit_->point;
    }
    if (ortho_ && base && tool_ != Tool::Rectangle && tool_ != Tool::Arc && tool_ != Tool::DimHorizontal && tool_ != Tool::DimVertical &&
        tool_ != Tool::DimAligned)
        return orthogonal(*base, pos);
    return pos;
}

void Canvas::finishEdit()
{
    activate(Tool::Select);
    if (changed)
        changed();
    refresh();
}

void Canvas::finishPolyline(bool closed)
{
    session.apply({oda::AddPolyline{Polyline{points_, closed}, session.layer()}});
    finishEdit();
}

void Canvas::clearCurvePreview()
{
    previewTimer_.stop();
    trimTarget_.reset();
    resultPreview_.clear();
}

void Canvas::updateCurvePreview()
{
    clearCurvePreview();
    if (preview_ && !pan_ && (tool_ == Tool::Extend || (tool_ == Tool::Fillet && filletFirst_)))
    {
        try
        {
            for (const auto &op : lineEdits(*preview_))
            {
                EntityInfo item;
                if (auto *v = std::get_if<oda::SetGeometry>(&op))
                    item.geometry = std::get<Line>(v->geometry);
                else if (auto *arc = std::get_if<oda::AddArc>(&op))
                    item.geometry = arc->arc;
                resultPreview_.push_back(std::move(item));
            }
        }
        catch (const std::exception &)
        {
            clearCurvePreview();
        }
        update();
        return;
    }
    if (!previewCurve || !preview_ || pan_ || (tool_ != Tool::Offset && tool_ != Tool::Trim))
        return;
    try
    {
        const auto op = curveAt(*preview_);
        resultPreview_ = previewCurve(op);
        if (auto *trim = std::get_if<oda::TrimEntity>(&op))
            trimTarget_ = trim->handle;
    }
    catch (const std::exception &)
    {
        // 悬停可能落在空白区或交点上。点击时重新求值并显示失败原因，避免刷屏。
        clearCurvePreview();
    }
    update();
}

oda::Edit Canvas::curveAt(Point3d point)
{
    const auto &boundaries = session.selection();
    if (tool_ == Tool::Offset)
    {
        if (!offset_ || boundaries.size() != 1)
            throw std::invalid_argument("请选择一条曲线并先输入正的偏移距离");
        return oda::OffsetEntity{*boundaries.begin(), *offset_, point};
    }
    const auto pixel = view.project(point);
    const auto radius = QPointF(4, 4) * devicePixelRatioF();
    std::optional<Handle> target;
    for (auto id : view.select((pixel - radius).toPoint(), (pixel + radius).toPoint(), true))
    {
        if (boundaries.count(id) || !session.model().visible(id) || target == id)
            continue;
        if (target)
            throw std::invalid_argument("拾取范围内有多个目标，请放大后再点选区段");
        target = id;
    }
    if (!target)
        throw std::invalid_argument("请点选边界以外的目标曲线");
    return oda::TrimEntity{*target, {boundaries.begin(), boundaries.end()}, point};
}

Handle Canvas::pickLine(Point3d point, bool skipBoundaries)
{
    const auto p = view.project(point);
    const auto r = QPointF(4, 4) * devicePixelRatioF();
    std::optional<Handle> target;
    for (auto id : view.select((p - r).toPoint(), (p + r).toPoint(), true))
    {
        if ((skipBoundaries && session.selection().count(id)) || !session.model().visible(id) ||
            !std::holds_alternative<Line>(session.model().entities.at(id).geometry))
            continue;
        if (target && *target != id)
            throw std::invalid_argument("附近有多条直线，请放大或远离交点再试");
        target = id;
    }
    if (!target)
        throw std::invalid_argument("请点选目标直线");
    return *target;
}

std::vector<oda::Edit> Canvas::lineEdits(Point3d point)
{
    auto &ids = session.selection();
    if (tool_ == Tool::Extend)
        return drafting::extend(session.model(), pickLine(point, true), {ids.begin(), ids.end()}, point);
    return drafting::fillet(session.model(), filletFirst_.value(), points_.at(0), pickLine(point, false), point, filletRadius_.value());
}

Dimension Canvas::dimensionAt(Point3d point) const
{
    if (tool_ == Tool::DimRadius || tool_ == Tool::DimDiameter)
    {
        if (session.selection().size() != 1)
            throw std::invalid_argument("请重新选择一个圆");
        const auto &circle = std::get<Circle>(session.model().entities.at(*session.selection().begin()).geometry);
        const auto c = circle.center;
        const auto x = point.x - c.x, y = point.y - c.y, d = std::hypot(x, y);
        if (d <= distanceTolerance)
            throw std::invalid_argument("指定圆心以外的位置");
        return {tool_ == Tool::DimRadius ? DimensionKind::Radius : DimensionKind::Diameter,
                c,
                {c.x + x / d * circle.radius, c.y + y / d * circle.radius},
                {},
                0,
                std::max(0.0, d - circle.radius)};
    }
    return {tool_ == Tool::DimAligned ? DimensionKind::Aligned : DimensionKind::Linear, points_.at(0), points_.at(1), point,
            tool_ == Tool::DimVertical ? pi / 2 : 0};
}

void Canvas::acceptPoint(Point3d point, std::optional<double> value)
{
    const auto &ids = session.selection();
    if (tool_ == Tool::Polyline && points_.size() >= 3 && point.x == points_.front().x && point.y == points_.front().y)
    {
        finishPolyline(true);
        return;
    }
    if (tool_ == Tool::Text)
    {
        label_.position = point;
        session.apply({oda::AddText{label_, session.layer()}});
    }
    else if (tool_ == Tool::Block)
        session.apply({oda::DefineBlock{insert_.name, point, {ids.begin(), ids.end()}}});
    else if (tool_ == Tool::Insert)
    {
        insert_.position = point;
        insert_.layer = session.layer();
        session.apply({insert_});
    }
    else if (tool_ == Tool::Polar)
        session.apply(drafting::polar({ids.begin(), ids.end()}, point, polarCount_, polarDegrees_));
    else if (tool_ == Tool::DimRadius || tool_ == Tool::DimDiameter)
        session.apply({oda::AddDimension{dimensionAt(point), session.layer()}});
    else if (tool_ == Tool::Extend || tool_ == Tool::Fillet)
    {
        if (tool_ == Tool::Fillet && !filletFirst_)
        {
            if (!filletRadius_)
                throw std::invalid_argument("请先输入半径");
            filletFirst_ = pickLine(point, false);
            points_.push_back(point);
            prompt();
            update();
            return;
        }
        session.apply(lineEdits(point));
    }
    else if (tool_ == Tool::Trim || tool_ == Tool::Offset)
    {
        clearCurvePreview();
        update();
        session.apply({curveAt(point)});
    }
    else if (points_.empty() || tool_ == Tool::Polyline ||
             ((tool_ == Tool::Arc || tool_ == Tool::DimHorizontal || tool_ == Tool::DimVertical || tool_ == Tool::DimAligned) && points_.size() == 1))
    {
        if (!points_.empty())
            validatePlanar(Line{points_.back(), point});
        points_.push_back(point);
        preview_.reset();
        hit_.reset();
        prompt();
        update();
        return;
    }
    else
    {
        const auto base = points_.front();
        const auto dx = point.x - base.x, dy = point.y - base.y;
        switch (tool_)
        {
        case Tool::Line:
            session.apply({oda::AddLine{{base, point}, session.layer()}});
            break;
        case Tool::Circle:
            session.apply({oda::AddCircle{{base, value.value_or(std::hypot(dx, dy))}, session.layer()}});
            break;
        case Tool::Arc:
            session.apply({oda::AddArc{threePointArc(base, points_[1], point), session.layer()}});
            break;
        case Tool::Rectangle:
            session.apply({oda::AddPolyline{rectangle(base, point), session.layer()}});
            break;
        case Tool::DimHorizontal:
        case Tool::DimVertical:
        case Tool::DimAligned:
            session.apply({oda::AddDimension{dimensionAt(point), session.layer()}});
            break;
        case Tool::Mirror:
            session.apply(drafting::mirror({ids.begin(), ids.end()}, base, point));
            break;
        case Tool::Copy:
        case Tool::Rotate:
        {
            if (!value)
                validatePlanar(Line{base, point});
            const auto angle = value.value_or(std::atan2(dy, dx) * 180 / pi);
            std::vector<oda::Edit> batch;
            for (auto id : ids)
                if (tool_ == Tool::Copy)
                    batch.push_back(oda::CopyEntity{id, {dx, dy, 0}});
                else if (std::remainder(angle, 360.0) != 0)
                    batch.push_back(oda::RotateEntity{id, base, angle});
            session.apply(batch);
            break;
        }
        default:
            throw std::logic_error("当前工具不接受该点");
        }
    }
    finishEdit();
}

void Canvas::setAssistantPreview(std::optional<Circle> circle, Polyline path, double originalRadius)
{
    if (circle)
        validatePlanar(*circle);
    if (!path.points.empty())
        validatePlanar(path);
    assistantCircle_ = circle;
    assistantOriginalRadius_ = originalRadius;
    assistantPath_ = std::move(path);
    update();
}

void Canvas::locateAssistantPreview()
{
    if ((!assistantCircle_ && assistantPath_.points.empty()) || !ready())
        return;
    try
    {
        if (!topView())
            setView({});
        QPointF center;
        double radius = 0;
        if (assistantCircle_)
        {
            const auto &circle = *assistantCircle_;
            center = view.project(circle.center);
            auto edge = circle.center;
            edge.x += std::max(circle.radius, assistantOriginalRadius_);
            radius = QLineF(center, view.project(edge)).length();
        }
        else
        {
            QPointF low = view.project(assistantPath_.points.front()), high = low;
            for (auto point : assistantPath_.points)
            {
                const auto p = view.project(point);
                low = {std::min(low.x(), p.x()), std::min(low.y(), p.y())};
                high = {std::max(high.x(), p.x()), std::max(high.y(), p.y())};
            }
            center = (low + high) / 2;
            radius = std::max(high.x() - low.x(), high.y() - low.y()) / 2;
        }
        if (!std::isfinite(radius) || radius <= 0)
            throw std::runtime_error("当前视图无法定位预览，请检查坐标和尺寸");
        // 内核视口使用物理像素。仅应用户要求移动视图，取消任务不需要恢复数据库。
        const auto ratio = devicePixelRatioF();
        const QPointF anchor = QPointF(width(), height()) * (ratio / 2);
        view.pan(anchor - center);
        view.zoomAt(anchor, 0.32 * std::min(width(), height()) * ratio / radius);
        refresh();
    }
    catch (const std::exception &error)
    {
        report(error);
    }
}

void Canvas::setView(ViewAngles angles, bool fit, bool hidden)
{
#ifdef AGENT_OCCT
    if (!hidden)
        shaded_ = false;
    view.setShaded(shaded_);
#endif
    view.orient(angles, hidden);
    angles_ = angles;
    hidden_ = hidden;
    refresh(fit);
}

bool Canvas::showViewCube() const
{
    return !drawingTool() && (!topView() || visibleSolid_);
}

void Canvas::refresh(bool fit)
{
    // 平移、缩放和环绕不改变图纸版本，避免每一帧重新遍历模型空间。
    if (spatialRevision_ != session.revision())
    {
        const auto &model = session.model();
        visibleSolid_ = std::any_of(model.entities.begin(), model.entities.end(), [&](const auto &entry)
                                    { return std::holds_alternative<SolidInfo>(entry.second.geometry) && model.visible(entry.first); });
        spatialRevision_ = session.revision();
    }
    clearCurvePreview();
    if (snapRevision_ != session.revision())
        snapIndex_.reset();
    preview_.reset();
    hit_.reset();
    try
    {
        const auto ratio = devicePixelRatioF();
        view.resize(qRound(width() * ratio), qRound(height() * ratio));
        if (initial_)
            view.orient(angles_, hidden_);
        if (fit && !session.model().entities.empty())
            view.fit();
        frame_ = view.render();
        frame_.setDevicePixelRatio(ratio);
        initial_ = false;
    }
    catch (const std::exception &error)
    {
        frame_ = QImage();
        report(error);
    }
    update();
}

void Canvas::execute(const QString &command)
{
    const auto text = command.trimmed();
    const auto token = text.toUpper();
    if (auto angles = input::viewPreset(token))
    {
        cancelPreview();
        setView(*angles, true, hidden_);
        return;
    }
#ifdef AGENT_OCCT
    if (token == "SHADE")
    {
        cancelPreview();
        shaded_ = true;
        setView(angles_, false, true);
        return;
    }
#endif
    if (token == "HIDE" || token == "WIREFRAME")
    {
        cancelPreview();
        shaded_ = false;
        setView(angles_, false, token == "HIDE");
        return;
    }
    if (token == "INTERFERE")
    {
        cancelPreview();
        const auto &ids = session.selection();
        if (ids.size() != 2)
            throw std::invalid_argument("请按住 Shift 选择两个三维实体再检查干涉");
        const auto first = *ids.begin(), second = *ids.rbegin();
        const bool overlap = session.drawing().interferes(first, second);
        if (note)
            note(QString("干涉检查  %1 和 %2    %3")
                     .arg(QString::fromStdString(formatHandle(first)), QString::fromStdString(formatHandle(second)),
                          overlap ? "存在重叠体积" : "未发现重叠体积"));
        return;
    }
    if (draftingDialog(token))
        return;
    static const std::pair<const char *, Tool> tools[] = {{"MIRROR", Tool::Mirror},
                                                          {"EXTEND", Tool::Extend},
                                                          {"FILLET", Tool::Fillet},
                                                          {"DIMLINEAR", Tool::DimHorizontal},
                                                          {"DIMVERTICAL", Tool::DimVertical},
                                                          {"DIMALIGNED", Tool::DimAligned},
                                                          {"DIMRADIUS", Tool::DimRadius},
                                                          {"DIMDIAMETER", Tool::DimDiameter},
                                                          {"LINE", Tool::Line},
                                                          {"CIRCLE", Tool::Circle},
                                                          {"PLINE", Tool::Polyline},
                                                          {"POLYLINE", Tool::Polyline},
                                                          {"RECT", Tool::Rectangle},
                                                          {"RECTANG", Tool::Rectangle},
                                                          {"RECTANGLE", Tool::Rectangle},
                                                          {"ARC", Tool::Arc},
                                                          {"COPY", Tool::Copy},
                                                          {"ROTATE", Tool::Rotate},
                                                          {"OFFSET", Tool::Offset},
                                                          {"TRIM", Tool::Trim}};
    for (auto [name, tool] : tools)
        if (token == name)
        {
            activate(tool);
            return;
        }
    if (tool_ == Tool::Polyline && token == "U")
    {
        if (!points_.empty())
            points_.pop_back();
        hit_.reset();
        preview_.reset();
        prompt();
        update();
        return;
    }
    if (tool_ == Tool::Polyline && (token.isEmpty() || token == "C" || token == "CLOSE"))
    {
        finishPolyline(!token.isEmpty());
        return;
    }
    // 精确键入的坐标不经过正交和捕捉，鼠标与键盘共用提交逻辑。
    if (drawingTool() && !text.isEmpty() && (text.at(0).isDigit() || QString("+-.,").contains(text.at(0))))
    {
        if (tool_ == Tool::Fillet && !text.contains(','))
        {
            double r = input::number(text);
            if (r < 0)
                throw std::invalid_argument("半径不能为负");
            filletRadius_ = r;
            clearCurvePreview();
            prompt();
            update();
        }
        else if (tool_ == Tool::Offset && !text.contains(','))
        {
            const auto distance = input::number(text);
            if (distance <= distanceTolerance)
                throw std::invalid_argument("偏移距离必须大于零");
            clearCurvePreview();
            update();
            offset_ = distance;
            prompt();
        }
        else if ((tool_ == Tool::Circle || tool_ == Tool::Rotate) && !points_.empty() && !text.contains(','))
            acceptPoint(points_.front(), input::number(text));
        else
            acceptPoint(input::point(text));
        return;
    }
    if (tool_ != Tool::Select || box_)
        activate(Tool::Select);
    if (command.trimmed().compare("ZOOM_EXTENTS", Qt::CaseInsensitive) == 0)
    {
        refresh(true);
        return;
    }
    session.execute(command);
    if (changed)
        changed();
    const auto verb = token.simplified().section(' ', 0, 0);
    if (verb == "BOX" || verb == "CYLINDER" || verb == "SPHERE" || verb == "EXTRUDE")
        setView(topView() ? ViewAngles::isometric() : angles_, true, hidden_);
    else
        refresh();
}

void Canvas::resizeEvent(QResizeEvent *)
{
    refresh(initial_);
}

void Canvas::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), QColor("#18212d"));
    if (frame_.isNull())
    {
        p.setPen(Qt::white);
        p.drawText(rect(), Qt::AlignCenter, "视图不可用，请检查命令记录");
        return;
    }
    p.drawImage(QPoint(), frame_);
    p.setRenderHint(QPainter::Antialiasing);
    const auto ratio = devicePixelRatioF();
    auto project = [&](Point3d point) { return view.project(point) / ratio; };
    auto ring = [&](Point3d center, double radius)
    {
        Point3d edge = center;
        edge.x += radius;
        const auto origin = project(center), u = project(edge) - origin;
        const auto v = project({center.x, center.y + radius, center.z}) - origin;
        // 正交相机下圆投影为椭圆，侧视时退化成线段。
        if (topView())
            p.drawEllipse(origin, QLineF(QPointF(), u).length(), QLineF(QPointF(), u).length());
        else
        {
            QPolygonF path;
            for (int i = 0; i <= 96; ++i)
            {
                const auto angle = 2 * pi * i / 96;
                path << origin + u * std::cos(angle) + v * std::sin(angle);
            }
            p.drawPolyline(path);
        }
    };
    // 正式几何来自文档内核。Qt 叠加临时框选和绘制预览，不产生撤销记录。
    try
    {
        if (!topView())
            ui::paintSpatialAxes(p, size(), angles_);
        else if (guides_)
            ui::paintDraftingGuides(p, size(), project({0, 0, 0}), project({1, 0, 0}), project({0, 1, 0}));
        auto drawArc = [&](const Arc &arc)
        {
            QPolygonF samples;
            const auto radius = QLineF(project(arc.center), project(arcPoint(arc, 0))).length();
            const int count = static_cast<int>(std::clamp(std::ceil(arc.sweep * std::sqrt(radius)), 12.0, 2048.0));
            for (int i = 0; i <= count; ++i)
                samples << project(arcPoint(arc, double(i) / count));
            p.drawPolyline(samples);
        };
        auto stroke = [&](const std::vector<Point3d> &points, bool closed)
        {
            QPolygonF vertices;
            for (auto point : points)
                vertices << project(point);
            if (closed && !vertices.empty())
                vertices << vertices.first();
            p.drawPolyline(vertices);
        };
        auto grip = [&](Point3d point) { p.drawRect(QRectF(project(point) - QPointF(4, 4), QSizeF(8, 8))); };
        auto drawDim = [&](const Dimension &dim, bool value)
        {
            const auto a = dim.first, b = dim.second;
            const auto angle = dim.kind == DimensionKind::Aligned ? std::atan2(b.y - a.y, b.x - a.x) : dim.rotation;
            const auto co = std::cos(angle), si = std::sin(angle);
            auto projectToDim = [&](Point3d q)
            {
                const auto t = (q.x - dim.location.x) * co + (q.y - dim.location.y) * si;
                return Point3d{dim.location.x + t * co, dim.location.y + t * si};
            };
            auto left = a, right = b;
            if (dim.kind == DimensionKind::Linear || dim.kind == DimensionKind::Aligned)
            {
                left = projectToDim(a);
                right = projectToDim(b);
                p.drawLine(project(a), project(left));
                p.drawLine(project(b), project(right));
            }
            else if (dim.kind == DimensionKind::Diameter)
                left = {2 * a.x - b.x, 2 * a.y - b.y};
            p.drawLine(project(left), project(right));
            grip(left);
            grip(right);
            if (value)
                p.drawText((project(left) + project(right)) / 2 + QPointF(5, -6), QString::number(dim.measurement(), 'g', 8));
        };
        auto drawEntity = [&](const EntityInfo &entity)
        {
            const auto &geometry = entity.geometry;
            if (auto *line = std::get_if<Line>(&geometry))
                p.drawLine(project(line->start), project(line->end));
            else if (auto *circle = std::get_if<Circle>(&geometry); circle && circle->normal.z == 1)
                ring(circle->center, circle->radius);
            else if (auto *solid = std::get_if<SolidInfo>(&geometry); solid && solid->extents)
                ui::paintSolidBounds(p, *solid->extents, project);
            else if (entity.planar())
            {
                if (auto *d = std::get_if<Dimension>(&geometry))
                    drawDim(*d, false);
                if (auto *t = std::get_if<TextLabel>(&geometry))
                    grip(t->position);
                if (auto *b = std::get_if<BlockInstance>(&geometry))
                    grip(b->position);
                if (auto *arc = std::get_if<Arc>(&geometry))
                    drawArc(*arc);
                if (auto *path = std::get_if<Polyline>(&geometry))
                    stroke(path->points, path->closed);
            }
        };
        auto drawSelection = [&]
        {
            for (auto handle : session.selection())
                drawEntity(session.model().entities.at(handle));
        };
        p.setPen(QPen(QColor("#48d8f2"), 2));
        drawSelection();
        if (filletFirst_ && session.model().visible(*filletFirst_))
            drawEntity(session.model().entities.at(*filletFirst_));
        if (preview_ && (tool_ == Tool::Text || tool_ == Tool::Insert || tool_ == Tool::Block || tool_ == Tool::Polar))
        {
            grip(*preview_);
            if (tool_ == Tool::Text || tool_ == Tool::Insert)
                p.drawText(project(*preview_) + QPointF(7, -6), QString::fromStdWString(tool_ == Tool::Text ? label_.content : insert_.name));
        }
        if (preview_ && (tool_ == Tool::DimRadius || tool_ == Tool::DimDiameter))
        {
            try
            {
                auto d = dimensionAt(*preview_);
                drawDim(d, true);
                p.drawLine(project(d.second), project(*preview_));
            }
            catch (const std::invalid_argument &)
            {
            }
        }
        if (trimTarget_)
        {
            // 红色底线中没有被绿色保留段覆盖的部分，就是将要删除的区段。
            p.setPen(QPen(QColor("#ff8072"), 2));
            drawEntity(session.model().entities.at(*trimTarget_));
        }
        if (!resultPreview_.empty())
        {
            p.setPen(QPen(QColor("#77ebae"), 2.5, trimTarget_ ? Qt::SolidLine : Qt::DashLine));
            for (const auto &entity : resultPreview_)
                drawEntity(entity);
        }
        if (!assistantPath_.points.empty())
        {
            p.setPen(QPen(QColor("#77ebae"), 2, Qt::DashLine));
            stroke(assistantPath_.points, assistantPath_.closed);
        }
        if (assistantCircle_)
        {
            const auto &circle = *assistantCircle_;
            const auto center = project(circle.center);
            const QColor green("#77ebae");
            const double radius = QLineF(center, project({circle.center.x + circle.radius, circle.center.y})).length();
            const QRectF bounds(center - QPointF(radius, radius), QSizeF(2 * radius, 2 * radius));
            // 圆可能远在视野外。避免向 Qt 提交超大虚线圆，定位前仍给出可见提示。
            if (bounds.intersects(rect()) && radius <= 4.0 * std::max(width(), height()))
            {
                p.setPen(QPen(green, 2, Qt::DashLine));
                ring(circle.center, circle.radius);
                p.setPen(QPen(green, 1.5));
                p.drawLine(center - QPointF(7, 0), center + QPointF(7, 0));
                p.drawLine(center - QPointF(0, 7), center + QPointF(0, 7));
                p.drawText(center + QPointF(10, -10), QString("预览  R%1").arg(circle.radius, 0, 'g', 10));
            }
            if (radius < 4 || !QRectF(rect()).contains(bounds))
            {
                p.setPen(green);
                p.drawText(QPointF(12, 24), "请在 AI 助手点击“定位预览”查看完整圆");
            }
        }
        if (!points_.empty() && tool_ != Tool::Fillet)
        {
            p.setPen(QPen(QColor("#60d8ed"), 1.3, Qt::DashLine));
            const auto base = points_.back();
            const auto end = preview_.value_or(base);
            const auto dx = end.x - base.x, dy = end.y - base.y;
            if (tool_ == Tool::Rectangle)
                stroke({base, {end.x, base.y}, end, {base.x, end.y}}, true);
            else if ((tool_ == Tool::DimHorizontal || tool_ == Tool::DimVertical || tool_ == Tool::DimAligned) && points_.size() == 2)
                drawDim(dimensionAt(end), true);
            else if (tool_ == Tool::Arc && points_.size() == 2)
            {
                try
                {
                    drawArc(threePointArc(points_.front(), base, end));
                }
                catch (const std::invalid_argument &)
                {
                    stroke({points_.front(), base, end}, false);
                }
            }
            else
            {
                stroke(points_, false);
                p.drawLine(project(base), project(end));
                if (tool_ == Tool::Circle)
                    ring(base, std::hypot(dx, dy));
                else if (preview_ && (tool_ == Tool::Copy || tool_ == Tool::Rotate || tool_ == Tool::Mirror))
                {
                    p.save();
                    if (tool_ == Tool::Copy)
                        p.translate(project(end) - project(base));
                    else
                    {
                        p.translate(project(base));
                        p.rotate(-std::atan2(dy, dx) * 180 / pi);
                        if (tool_ == Tool::Mirror)
                        {
                            p.scale(1, -1);
                            p.rotate(std::atan2(dy, dx) * 180 / pi);
                        }
                        p.translate(-project(base));
                    }
                    drawSelection();
                    p.restore();
                }
            }
            p.setPen(QPen(QColor("#88e1fa"), 1.6));
            p.drawEllipse(project(base), 3, 3);
        }
        if (hit_)
        {
            const auto pos = project(hit_->point);
            p.setPen(QPen(QColor("#ffcd58"), 2));
            if (hit_->kind == SnapKind::Center)
                p.drawEllipse(pos, 6, 6);
            else if (hit_->kind == SnapKind::Intersection)
            {
                p.drawLine(pos - QPointF(5, 5), pos + QPointF(5, 5));
                p.drawLine(pos - QPointF(-5, 5), pos + QPointF(-5, 5));
            }
            else if (hit_->kind == SnapKind::Midpoint)
                p.drawPolygon(QPolygonF({pos + QPointF(0, -6), pos + QPointF(6, 5), pos + QPointF(-6, 5)}));
            else
                p.drawRect(QRectF(pos - QPointF(5, 5), QSizeF(10, 10)));
            p.drawText(pos + QPointF(10, -10), snapLabel(hit_->kind));
        }
    }
    catch (const std::exception &e)
    {
        report(e);
    }
    if (showViewCube())
        ui::ViewCube(size(), angles_).paint(p, cursor_, hidden_, shaded_);
    if (box_)
    {
        const auto crossing = cursor_.x() < box_->x();
        QColor color(crossing ? "#52d6a4" : "#56b0fa");
        p.setPen(QPen(color, 1, crossing ? Qt::DashLine : Qt::SolidLine));
        color.setAlpha(36);
        p.setBrush(color);
        p.drawRect(QRect(*box_, cursor_).normalized());
    }
}

void Canvas::mousePressEvent(QMouseEvent *e)
{
    cursor_ = e->pos();
    if (e->button() == Qt::MiddleButton)
    {
        clearCurvePreview();
        orbiting_ = e->modifiers().testFlag(Qt::ShiftModifier) && !drawingTool() && !box_;
        pan_ = cursor_;
        return;
    }
    if (e->button() == Qt::RightButton)
    {
        activate(Tool::Select);
        return;
    }
    if (e->button() != Qt::LeftButton || !ready())
        return;
    if (tool_ == Tool::Select)
    {
        if (showViewCube() && !pan_ && !e->modifiers())
        {
            pressedView_ = ui::ViewCube(size(), angles_).commandAt(e->localPos());
            if (!pressedView_.isEmpty())
                return;
        }
        box_ = cursor_;
        return;
    }
    try
    {
        acceptPoint(pickPoint(e->localPos()));
    }
    catch (const std::exception &error)
    {
        report(error);
    }
}

void Canvas::mouseMoveEvent(QMouseEvent *e)
{
    const auto area = ui::ViewCube::area(size());
    if (showViewCube() && (area.contains(cursor_) || area.contains(e->pos())))
        update(area);
    cursor_ = e->pos();
    if (!ready())
        return;
    try
    {
        const auto ratio = devicePixelRatioF();
        if (pan_)
        {
            const auto delta = cursor_ - *pan_;
            pan_ = cursor_;
            if (orbiting_)
                setView(angles_.orbit(-delta.x() * 0.008, -delta.y() * 0.008), false, hidden_);
            else
            {
                view.pan(QPointF(delta) * ratio);
                refresh();
            }
        }
        if (!topView())
        {
            if (coordinates)
                coordinates("三维视图    Shift + 中键旋转    VTOP 俯视");
            if (box_)
                update();
            return;
        }
        const auto pos = pickPoint(e->localPos());
        preview_ = pos;
        if ((tool_ == Tool::Trim || tool_ == Tool::Extend || filletFirst_ || offset_) && !pan_ && !previewTimer_.isActive())
            previewTimer_.start();
        if (coordinates)
        {
            auto label = QString("X  %1     Y  %2").arg(pos.x, 0, 'f', 3).arg(pos.y, 0, 'f', 3);
            if (hit_)
                label += "    " + snapLabel(hit_->kind);
            if (!points_.empty())
            {
                const auto base = points_.back();
                const auto dx = pos.x - base.x, dy = pos.y - base.y;
                if (tool_ == Tool::Rotate)
                    label += QString("    角度  %1°").arg(std::atan2(dy, dx) * 180 / pi, 0, 'f', 2);
                else if (tool_ == Tool::Rectangle)
                    label += QString("    %1 × %2").arg(std::abs(dx), 0, 'f', 2).arg(std::abs(dy), 0, 'f', 2);
                else
                    label += QString(tool_ == Tool::Circle ? "    半径  %1" : "    长度  %1").arg(std::hypot(dx, dy), 0, 'f', 3);
            }
            coordinates(label);
        }
        if (box_ || drawingTool())
            update();
    }
    catch (const std::exception &error)
    {
        report(error);
    }
}

void Canvas::mouseReleaseEvent(QMouseEvent *e)
{
    if (e->button() == Qt::MiddleButton)
    {
        pan_.reset();
        orbiting_ = false;
    }
    // 在同一面按下再松开才切换，拖出立方体取消操作。视图点击不触发实体拾取。
    if (e->button() == Qt::LeftButton && !pressedView_.isEmpty())
    {
        const auto token = pressedView_;
        pressedView_.clear();
        if (showViewCube() && token == ui::ViewCube(size(), angles_).commandAt(e->localPos()))
        {
            try
            {
                execute(token);
            }
            catch (const std::exception &error)
            {
                report(error);
            }
        }
        return;
    }
    if (e->button() != Qt::LeftButton || !box_)
        return;
    auto a = *box_;
    auto b = e->pos();
    box_.reset();
    const auto click = (a - b).manhattanLength() <= 4;
    const auto crossing = click || b.x() < a.x();
    if (click)
    {
        a = b - QPoint(4, 4);
        b += QPoint(4, 4);
    }
    try
    {
        const auto ratio = devicePixelRatioF();
        const auto ids = view.select(a * ratio, b * ratio, crossing);
        session.select(ids, e->modifiers().testFlag(Qt::ShiftModifier), e->modifiers().testFlag(Qt::ControlModifier));
        if (changed)
            changed();
    }
    catch (const std::exception &error)
    {
        report(error);
    }
    update();
}

void Canvas::wheelEvent(QWheelEvent *e)
{
    if (!ready())
        return;
    try
    {
        view.zoomAt(e->position() * devicePixelRatioF(), std::pow(1.2, e->angleDelta().y() / 120.0));
        refresh();
    }
    catch (const std::exception &error)
    {
        report(error);
    }
}

void Canvas::keyPressEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Escape)
    {
        if (tool_ == Tool::Select && !box_)
            session.select({}, false, false);
        activate(Tool::Select);
        if (changed)
            changed();
        return;
    }
    if (tool_ == Tool::Polyline && (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter))
    {
        try
        {
            finishPolyline(false);
        }
        catch (const std::exception &error)
        {
            report(error);
        }
        return;
    }
    if (tool_ == Tool::Polyline && e->key() == Qt::Key_Backspace)
    {
        execute("U");
        return;
    }
    if (e->key() == Qt::Key_Delete && !drawingTool())
    {
        try
        {
            execute("ERASE");
        }
        catch (const std::exception &error)
        {
            report(error);
        }
        return;
    }
    if (typeCommand && !e->text().isEmpty() && e->text().at(0).isPrint() && !(e->modifiers() & (Qt::ControlModifier | Qt::AltModifier)))
    {
        typeCommand(e->text());
        return;
    }
    QWidget::keyPressEvent(e);
}
} // namespace pythonoda
