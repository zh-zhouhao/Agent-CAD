#include "drawing/canvas.h"
#include <QKeyEvent>
#include <stdexcept>

namespace agentcad
{
/// 切换画布工具，清理上一个工具的状态并显示下一步提示。
/// @param tool 要激活的交互工具。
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
    if (tool != Tool::Select && spatial_)
        switchMode(false);
    tool_ = tool;
    if (toolChanged)
        toolChanged();
    setFocus();
    prompt();
    update();
}

/// 根据当前工具及已输入参数显示下一步操作提示。
void Canvas::prompt()
{
    if (!note)
        return;
    const bool first = points_.empty();
    switch (tool_)
    {
    case Tool::Select:
        note(spatial_ ? "右键拖动旋转视角，中键平移，左键拖动实体移动" : "选择实体或拖动框选，Shift 加选，Ctrl 移除");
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

/// 分派相机、对话框、交互工具或含完整参数的 CAD 命令。
/// @param command 命令行原始输入。
void Canvas::execute(const QString &command)
{
    const auto text = command.trimmed();
    const auto token = text.toUpper();
    if (orbit_ || pan_ || box_ || move_)
        cancelGesture();
    // 优先处理相机和交互命令。带完整参数的绘图命令在末尾交给 Session。
    if (viewCommand(token))
        return;
    if (token == "FACEINFO" || token == "EDGEINFO" || token == "VERTEXINFO")
    {
        beginInspection(token == "FACEINFO" ? occt::PickKind::Face : token == "EDGEINFO" ? occt::PickKind::Edge : occt::PickKind::Vertex);
        return;
    }
    inspectionKind_.reset();
    if (token == "CHECK3D" || token == "DIST3D")
    {
        measureSelection(token == "DIST3D");
        return;
    }
    if (token == "INTERFERE")
    {
        cancelPreview();
        const auto &ids = session.selection();
        if (ids.size() != 2)
            throw std::invalid_argument("请按住 Shift 选择两个三维实体再检查干涉");
        const auto first = *ids.begin(), second = *ids.rbegin();
        const bool overlap = session.document().interferes(first, second);
        if (note)
            note(QString("干涉检查  %1 和 %2    %3")
                     .arg(QString::fromStdString(formatHandle(first)), QString::fromStdString(formatHandle(second)),
                          overlap ? "存在重叠体积" : "未发现重叠体积"));
        return;
    }
    if (token == "EDIT3D")
    {
        cancelPreview();
        editSolidDialog();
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
    if (tool_ != Tool::Select)
        activate(Tool::Select);
    if (token == "ZOOM_EXTENTS")
    {
        refresh(true);
        return;
    }
    // 在会话中完成写入后才通知属性和工具栏，回显读到的是同一份已更新快照。
    session.execute(command);
    if (changed)
        changed();
    const auto verb = token.simplified().section(' ', 0, 0);
    if (verb == "BOX" || verb == "CYLINDER" || verb == "SPHERE" || verb == "EXTRUDE")
        showSolids();
    else
        refresh();
}

/// 将画布键盘事件分派到取消、完成绘图或命令输入。
/// @param e Qt 按键事件。
void Canvas::keyPressEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Escape)
    {
        if (tool_ == Tool::Select && !box_ && !orbit_ && !pan_ && !move_)
        {
            if (!inspectionKind_ && !measurement())
                session.select({}, false, false);
            measurement_.reset();
        }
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
        if (inspectionKind_)
        {
            if (note)
                note("当前正在查询，请先按 Esc 退出，再删除实体");
            return;
        }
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
} // namespace agentcad
