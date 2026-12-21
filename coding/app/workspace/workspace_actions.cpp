#include "recording/recording_window.h"
#include "scripting/python_console.h"
#include "ui/icons.h"
#include "workspace/workspace.h"
// MSVC 在实例化 Abseil 的哈希探测模板时误报不可达分支，仅在第三方头文件内调整。
#pragma warning(push)
#pragma warning(disable : 4702)
#include <absl/container/flat_hash_map.h>
#include <absl/strings/str_cat.h>
#pragma warning(pop)
#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QComboBox>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QStatusBar>
#include <QTabWidget>
#include <QToolBar>
#include <QToolButton>
#include <algorithm>

namespace agentcad
{
using ui::Glyph;
using ui::icon;

// 同一动作只注册一次。工具栏、菜单、状态栏引用同一个 QAction，快捷键和可用性不会分叉。
// 稳定 ID 与显示语言解耦，Abseil 容器局限在桌面实现内，不穿过 SDK 或 Python DLL 边界。
class ActionRegistry final : public QObject
{
public:
    using QObject::QObject;

    /// 注册并配置可供多个界面入口共用的动作。
    /// @param menu 拥有动作的菜单。
    /// @param id 动作稳定标识。
    /// @param glyph 动作图标。
    /// @param label 菜单显示文字。
    /// @param key 可选快捷键。
    QAction *add(QMenu *menu, const char *id, Glyph glyph, const QString &label, const QKeySequence &key = {})
    {
        auto *item = menu->addAction(icon(glyph), label);
        if (!items_.emplace(id, item).second)
            throw std::logic_error(absl::StrCat("Duplicate desktop action: ", id));
        item->setObjectName(QString::fromStdString(absl::StrCat("action.", id)));
        item->setShortcut(key);
        item->setToolTip(key.isEmpty() ? label : label + "  (" + key.toString(QKeySequence::NativeText) + ")");
        return item;
    }

    /// 按照稳定标识返回先前注册的动作。
    /// @param id 用于查找的动作标识。
    QAction *get(const char *id) const
    {
        return items_.at(id);
    }

private:
    absl::flat_hash_map<std::string, QAction *> items_;
};

/// 创建菜单、工具栏、快捷键和状态栏开关，并绑定行为。
void Workspace::buildActions()
{
    actions_ = new ActionRegistry(this);
    auto *brand = new QWidget;
    auto *brandLayout = new QHBoxLayout(brand);
    brandLayout->setContentsMargins(6, 0, 4, 0);
    auto *logo = new QLabel;
    logo->setPixmap(icon(Glyph::Brand).pixmap(windowHandle(), QSize(21, 21)));
    auto *title = new QLabel(QApplication::applicationName());
    title->setObjectName("brand");
    brandLayout->addWidget(logo);
    brandLayout->addWidget(title);
    menuBar()->setCornerWidget(brand, Qt::TopLeftCorner);

    auto *files = menuBar()->addMenu("文件(&F)");
    // 注册动作并连接触发信号，处理函数抛出的标准异常统一写入命令日志。
    // 参数 menu 为动作所属菜单，id 为动作标识，glyph 为图标类型，label 为动作显示名称，
    // key 为快捷键，handler 为触发时执行的回调。
    auto action = [this](QMenu *menu, const char *id, Glyph glyph, const QString &label, const QKeySequence &key, auto handler)
    {
        auto *item = actions_->add(menu, id, glyph, label, key);
        connect(item, &QAction::triggered, this,
                // 执行菜单动作的处理器，异常统一写入工作区日志。
                [this, handler]
                {
                    try
                    {
                        handler();
                    }
                    catch (const std::exception &error)
                    {
                        log(QString::fromUtf8(error.what()));
                    }
                });
        return item;
    };
    // 通过新建动作创建并切换到空白图纸。
    action(files, "new", Glyph::New, "新建", QKeySequence::New, [this] { addDrawing(); });
    // 通过打开动作选择并打开已有图纸。
    action(files, "open", Glyph::Open, "打开", QKeySequence::Open, [this] { open(); });
    recentMenu_ = files->addMenu("最近打开");
    recentMenu_->setObjectName("recentFiles");
    connect(recentMenu_, &QMenu::aboutToShow, this, &Workspace::populateRecent);
    files->addSeparator();
    // 注册针对当前图纸的保存动作。
    // 参数 id 为动作标识，glyph 为图标类型，label 为动作显示名称，mode 为保存模式，key 为快捷键。
    auto saveAction = [&](const char *id, Glyph glyph, const QString &label, SaveMode mode, const QKeySequence &key)
    {
        action(files, id, glyph, label, key,
               // 用户触发保存时再读取当前图纸和登记的保存模式。
               [this, mode]
               {
                   if (current())
                       save(*current(), mode);
               });
    };
    saveAction("save", Glyph::Save, "保存", SaveMode::Save, QKeySequence::Save);
    saveAction("saveAs", Glyph::Save, "另存为…", SaveMode::SaveAs, QKeySequence("Ctrl+Shift+S"));
    saveAction("copy", Glyph::Copy, "保存副本", SaveMode::Copy, {});
    saveAction("step", Glyph::Copy, "导出 STEP 实体…", SaveMode::Step, {});
    actions_->get("step")->setToolTip("导出全部三维实体，包含隐藏层。二维图元、标注和图层请保存在工程内");
    files->addSeparator();
    connect(files->addAction("立即创建恢复副本"), &QAction::triggered, this, &Workspace::checkpoint);
    connect(files->addAction("检查未恢复图纸…"), &QAction::triggered, this,
            // 按需打开待恢复图纸列表，无候选时输出提示。
            [this]
            {
                if (RecoverySlot::pending(recoveryRoot_).isEmpty())
                    log("没有待恢复的图纸");
                else
                    offerRecovery();
            });
    files->addSeparator();

    // 把当前标签交给关闭流程处理。
    action(files, "close", Glyph::Close, "关闭当前图纸", QKeySequence::Close, [this] { closeTab(tabs_->currentIndex()); });
    auto *edit = menuBar()->addMenu("编辑(&E)");
    // 通过命令行的统一入口撤销。
    action(edit, "undo", Glyph::Undo, "撤销", QKeySequence::Undo, [this] { command("UNDO"); });
    // 通过命令行的统一入口重做。
    action(edit, "redo", Glyph::Redo, "重做", QKeySequence::Redo, [this] { command("REDO"); });
    edit->addSeparator();
    auto *draw = menuBar()->addMenu("绘图(&D)");
    // 交互工具在一组互斥动作中切换。syncActions() 用 toolMode 同步当前画布的工具选中状态。
    auto *tools = new QActionGroup(this);
    // 注册可选中的画布工具，将同一个动作放入菜单和工具栏。
    // 参数 menu 为动作所属菜单，id 为动作标识，glyph 为图标类型，label 为动作显示名称，
    // mode 为画布工具模式。
    auto tool = [&](QMenu *menu, const char *id, Glyph glyph, const QString &label, Canvas::Tool mode)
    {
        auto *item = action(menu, id, glyph, label, {},
                            // 用户触发动作时在当前画布切换到登记的工具。
                            [this, mode]
                            {
                                if (current())
                                    current()->activate(mode);
                            });
        item->setCheckable(true);
        tools->addAction(item);
        item->setProperty("toolMode", int(mode));
    };
    tool(edit, "select", Glyph::Select, "选择", Canvas::Tool::Select);
    tool(draw, "line", Glyph::Line, "直线", Canvas::Tool::Line);
    tool(draw, "circle", Glyph::Circle, "圆", Canvas::Tool::Circle);
    tool(draw, "pline", Glyph::Polyline, "多段线", Canvas::Tool::Polyline);
    tool(draw, "arc", Glyph::Arc, "圆弧", Canvas::Tool::Arc);
    tool(draw, "rect", Glyph::Rectangle, "矩形", Canvas::Tool::Rectangle);
    tool(edit, "duplicate", Glyph::Duplicate, "复制", Canvas::Tool::Copy);
    tool(edit, "rotate", Glyph::Rotate, "旋转", Canvas::Tool::Rotate);
    tool(edit, "offset", Glyph::Offset, "偏移", Canvas::Tool::Offset);
    tool(edit, "trim", Glyph::Trim, "修剪", Canvas::Tool::Trim);
    // 菜单操作复用命令行的 command() 入口，例如 ARRAY 和 ARRAYPOLAR。
    // 参数 menu 为动作所属菜单，id 为动作标识，glyph 为图标类型，label 为动作显示名称，
    // token 为对话框命令词。
    auto dialogAction = [&](QMenu *menu, const char *id, Glyph glyph, const QString &label, const char *token)
    // 触发菜单项时执行登记的命令词，命令分发器处理当前活动图纸。
    { action(menu, id, glyph, label, {}, [this, token] { command(token); }); };
    tool(edit, "mirror", Glyph::Mirror, "镜像", Canvas::Tool::Mirror);
    dialogAction(edit, "array", Glyph::Array, "矩形阵列…", "ARRAY");
    dialogAction(edit, "polar", Glyph::Array, "环形阵列…", "ARRAYPOLAR");
    tool(edit, "extend", Glyph::Extend, "延伸", Canvas::Tool::Extend);
    tool(edit, "fillet", Glyph::Fillet, "圆角", Canvas::Tool::Fillet);
    auto *dim = menuBar()->addMenu("标注(&A)");
    tool(dim, "dimlinear", Glyph::Dimension, "水平尺寸", Canvas::Tool::DimHorizontal);
    tool(dim, "dimvertical", Glyph::Dimension, "垂直尺寸", Canvas::Tool::DimVertical);
    tool(dim, "dimaligned", Glyph::Dimension, "对齐尺寸", Canvas::Tool::DimAligned);
    dim->addSeparator();
    tool(dim, "dimradius", Glyph::Circle, "半径（先选圆）", Canvas::Tool::DimRadius);
    tool(dim, "dimdiameter", Glyph::Circle, "直径（先选圆）", Canvas::Tool::DimDiameter);
    dim->addSeparator();
    dialogAction(dim, "text", Glyph::Text, "单行文字…", "TEXT");
    dialogAction(dim, "textedit", Glyph::Edit, "编辑文字…", "TEXTEDIT");
    draw->addAction(actions_->get("text"));
    auto *blocks = menuBar()->addMenu("块(&B)");
    dialogAction(blocks, "block", Glyph::Add, "从选集创建块…", "BLOCK");
    dialogAction(blocks, "blocks", Glyph::Block, "管理与插入块…", "BLOCKS");
    action(edit, "move", Glyph::Move, "移动", {},
           // 先在命令行填入移动命令草稿，等待用户输入平移量。
           [this]
           {
               input_->setText("MOVE ");
               focusCommand();
               log("输入平移量，例如 MOVE 10,-5");
           });
    // 通过命令分发器删除当前选集。
    action(edit, "erase", Glyph::Erase, "删除", {}, [this] { command("ERASE"); });
    auto *spatial = menuBar()->addMenu("三维(&M)");
    spatial->setObjectName("modelingMenu");
    dialogAction(spatial, "box", Glyph::Block, "长方体…", "BOX");
    dialogAction(spatial, "cylinder", Glyph::Cylinder, "圆柱体…", "CYLINDER");
    dialogAction(spatial, "sphere", Glyph::Sphere, "球体…", "SPHERE");
    dialogAction(spatial, "extrude", Glyph::Extrude, "拉伸所选轮廓…", "EXTRUDE");
    dialogAction(spatial, "edit3d", Glyph::Edit, "编辑位置与尺寸…", "EDIT3D");
    dialogAction(spatial, "rotate3d", Glyph::Rotate, "绕空间轴旋转…", "ROTATE3D");
    spatial->addSeparator();
    dialogAction(spatial, "check3d", Glyph::Properties, "实体检查与物性", "CHECK3D");
    dialogAction(spatial, "dist3d", Glyph::Dimension, "最小间距", "DIST3D");
    dialogAction(spatial, "interfere", Glyph::Hidden, "干涉检查", "INTERFERE");
    auto *inspect = spatial->addMenu("点选查询");
    dialogAction(inspect, "faceinfo", Glyph::Properties, "面面积与法向", "FACEINFO");
    dialogAction(inspect, "edgeinfo", Glyph::Dimension, "边长与半径", "EDGEINFO");
    dialogAction(inspect, "vertexinfo", Glyph::Properties, "顶点坐标", "VERTEXINFO");
    spatial->addSeparator();
    dialogAction(spatial, "unite", Glyph::Add, "并集…", "UNION");
    dialogAction(spatial, "subtract", Glyph::Trim, "差集 / 切孔…", "SUBTRACT");
    dialogAction(spatial, "intersect", Glyph::Mirror, "交集…", "INTERSECT");
    spatial->addSeparator();
    auto *view = menuBar()->addMenu("视图(&V)");
    dialogAction(view, "mode2d", Glyph::Grid, "二维绘图", "MODE2D");
    dialogAction(view, "mode3d", Glyph::Block, "三维建模", "MODE3D");
    for (const auto id : {"mode2d", "mode3d"})
        actions_->get(id)->setCheckable(true);
    view->addSeparator();
    auto *directions = view->addMenu("标准视图");
    // 经命令分发器切换到等轴测视图。
    action(directions, "iso", Glyph::Block, "等轴测", QKeySequence("Ctrl+Alt+I"), [this] { command("VISO"); });
    // 经命令分发器切换到俯视视图。
    action(directions, "top", Glyph::Grid, "俯视", QKeySequence("Ctrl+Alt+T"), [this] { command("VTOP"); });
    dialogAction(directions, "front", Glyph::Rectangle, "正视", "VFRONT");
    dialogAction(directions, "right", Glyph::Rectangle, "右视", "VRIGHT");
    dialogAction(directions, "left", Glyph::Rectangle, "左视", "VLEFT");
    dialogAction(directions, "back", Glyph::Rectangle, "后视", "VBACK");
    dialogAction(directions, "bottom", Glyph::Rectangle, "仰视", "VBOTTOM");
    spatial->addAction(actions_->get("iso"));
    spatial->addAction(actions_->get("top"));
    spatial->addMenu(directions);
    dialogAction(spatial, "shade", Glyph::Block, "实体着色", "SHADE");
    dialogAction(spatial, "wireframe", Glyph::Block, "线框", "WIREFRAME");
    dialogAction(spatial, "hideLines", Glyph::Hidden, "消隐", "HIDE");
    // 执行全图命令，使当前相机适配图纸范围。
    action(view, "extents", Glyph::Zoom, "全图", Qt::Key_F3, [this] { command("ZOOM_EXTENTS"); });
    action(view, "zoomSelection", Glyph::Zoom, "聚焦选集", QKeySequence("Shift+F3"), [this] { command("ZOOM_SELECTION"); });
    dialogAction(view, "isolateObjects", Glyph::Select, "隔离选集", "ISOLATEOBJECTS");
    dialogAction(view, "hideObjects", Glyph::Hidden, "临时隐藏选集", "HIDEOBJECTS");
    dialogAction(view, "showAll", Glyph::Visible, "恢复显示", "SHOWALL");
    view->addSeparator();
    grid_ = actions_->add(view, "grid", Glyph::Grid, "栅格", Qt::Key_F7);
    grid_->setToolTip("显示模型栅格和 XY 方向 (F7)");
    grid_->setCheckable(true);
    grid_->setChecked(true);
    connect(grid_, &QAction::toggled, this,
            // 把网格显示开关同步到所有已打开的画布。
            // 参数 enabled 为是否显示网格辅助线。
            [this](bool enabled)
            {
                for (int i = 0; i < tabs_->count(); ++i)
                    static_cast<Canvas *>(tabs_->widget(i))->setGuides(enabled);
            });
    ortho_ = actions_->add(view, "ortho", Glyph::Ortho, "正交", Qt::Key_F8);
    ortho_->setCheckable(true);
    ortho_->setToolTip("水平或垂直绘制，精确输入与对象捕捉优先 (F8)");
    connect(ortho_, &QAction::toggled, this,
            // 把正交开关同步到所有已打开的画布，并在命令区提示。
            // 参数 enabled 为是否启用正交限制。
            [this](bool enabled)
            {
                for (int i = 0; i < tabs_->count(); ++i)
                    static_cast<Canvas *>(tabs_->widget(i))->setOrtho(enabled);
                log(enabled ? "已开启正交" : "已关闭正交");
            });
    snap_ = actions_->add(view, "snap", Glyph::Snap, "对象捕捉", Qt::Key_F9);
    snap_->setCheckable(true);
    snap_->setChecked(true);
    snap_->setToolTip("捕捉端点、中点、圆心、象限点、交点和垂足 (F9)");
    connect(snap_, &QAction::toggled, this,
            // 把对象捕捉开关同步到所有已打开的画布，并在命令区提示。
            // 参数 enabled 为是否启用对象捕捉。
            [this](bool enabled)
            {
                for (int i = 0; i < tabs_->count(); ++i)
                    static_cast<Canvas *>(tabs_->widget(i))->setSnapping(enabled);
                log(enabled ? "已开启对象捕捉" : "已关闭对象捕捉");
            });
    // 面板开关使用 ADS 自己的 QAction，从菜单切换后可见状态会自动回显。
    addPanelMenu(view);
    auto *scriptsMenu = menuBar()->addMenu("Python(&P)");
    scriptsMenu->setObjectName("pythonMenu");
    // 打开并聚焦当前图纸的 Python 控制台。
    action(scriptsMenu, "pythonConsole", Glyph::PythonConsole, "Python 控制台", QKeySequence("Ctrl+Shift+P"), [this] { focusPythonConsole(); })
        ->setIconText("控制台");
    action(scriptsMenu, "run", Glyph::Run, "运行脚本", QKeySequence("Ctrl+Shift+R"),
           // 用户选择可信脚本后，通过当前图纸的 Python 控制台执行。
           [this]
           {
               if (!current())
                   return;
               const auto file = QFileDialog::getOpenFileName(this, "仅运行可信的本地脚本", {}, "Python (*.py)");
               if (file.isEmpty())
                   return;
               focusPythonConsole();
               pythonConsole_->runFile(file);
           });
    action(scriptsMenu, "recorder", Glyph::Record, "绘图录制器", QKeySequence("Ctrl+Shift+M"),
           // 首次调用时创建录制器，之后复用同一个窗口。
           [this]
           {
               if (!recorder_)
                   recorder_ = new RecordingWindow(*this);
               recorder_->present();
           })
        ->setIconText("录制");
    // 打开插件管理界面。
    action(scriptsMenu, "plugins", Glyph::Plugin, "插件", {}, [this] { managePlugins(); });
    // 打开助手并恢复任务输入焦点。
    action(scriptsMenu, "assistant", Glyph::Assistant, "AI 助手", QKeySequence("Ctrl+Shift+I"), [this] { focusAssistant(); });
    auto *help = menuBar()->addMenu("帮助(&H)");
    action(help, "help", Glyph::Help, "帮助", Qt::Key_F1,
           // 打开命令与操作速查对话框。
           [this]
           {
               QMessageBox::information(
                   this, "命令与操作",
                   "LINE 0,0 120,0    绘制直线\nCIRCLE 60,30 12    绘制圆\nLAYER 轮廓    建层并设为绘制目标\nCHPROP 轮廓    批量改层\n"
                   "RADIUS 6    统一选中圆的半径，双击属性可修改圆心、半径和线段端点。\n"
                   "LAYLOCK / LAYUNLOCK / LAYOFF / LAYON 加图层名，锁定、解锁、隐藏和显示图层。\n"
                   "Ctrl+Shift+P 打开 Python 控制台。Enter 执行单行，Ctrl+Enter 运行多行或选区。Ctrl+Shift+R 运行脚本文件。\n"
                   "Ctrl+Shift+I 打开 AI 助手，选择知识库并预览孔位方案。\n"
                   "Ctrl+Shift+M 打开绘图录制器，开始后点击状态栏的停止录制，预览或导出 Python 脚本。\n"
                   "Ctrl+9 转到命令行，F7 切换栅格和 XY 方向。\n"
                   "F8 正交，F9 对象捕捉，精确坐标优先。↑ ↓ 查看历史。\n"
                   "PLINE 逐点绘制，Enter 完成，C 闭合，U 撤回一点。ARC 依次指定起点、经过点、终点。RECTANG 指定两个对角点。\n"
                   "先选择对象，再 COPY 10,0 或 ROTATE 0,0 90。OFFSET 输入距离再点选一侧。\n"
                   "先选择一条或多条边界，TRIM 点选要剪掉的区段。\n"
                   "标注  DIMLINEAR 水平、DIMVERTICAL 垂直、DIMALIGNED 对齐。先选圆再 DIMRADIUS 或 DIMDIAMETER。\n"
                   "TEXT 0,0 3 0 零件A    单行文字，TEXTEDIT 编辑。BLOCK 创建块，BLOCKS 管理与插入。\n"
                   "选对象后 MIRROR 指定轴线。ARRAY 2 3 40 20 矩形阵列，ARRAYPOLAR 0,0 6 环形阵列。\n"
                   "EXTEND 先选边界再点直线端。FILLET 输入半径再点两条直线的保留侧。\n"
                   "三维    BOX 0,0,0 100 60 10    CYLINDER 10,10,-1 3 12    SPHERE 0,0,15 5\n"
                   "选轮廓后 EXTRUDE 10。双击实体编辑位置与尺寸，SCALE3D 2 或 ROTATE3D 0,0,0 1,0,0 90。\n"
                   "选一个实体后 CHECK3D 检查拓扑与物性。选两个实体后 DIST3D 测间距，INTERFERE 检查干涉。\n"
                   "在三维 → 点选查询中连续查询面、边、顶点，Esc 退出。\n"
                   "VISO 等轴测，VTOP 俯视，VFRONT 正视，VRIGHT 右视。三维中右键拖动旋转，也可用 Alt + 左键或 Shift + 中键。\n"
                   "Shift+F3 聚焦选集。三维中 ISOLATEOBJECTS 隔离，HIDEOBJECTS 临时隐藏，SHOWALL 恢复显示。\n"
                   "MOVE 10,-5    按偏移量移动选集\nERASE    删除选集\n"
                   "UNDO / REDO    撤销与重做\nZOOM_EXTENTS    全图\n\n中键平移，滚轮缩放，Shift 加选，Ctrl 移除，Esc 取消。\n"
                   "Ctrl+S 保存工作图，Ctrl+Shift+S 另存为。外部原图受保护。保存副本保留当前路径与修改标记。\n\n"
                   "SHADE 实体着色，HIDE 消隐，WIREFRAME 线框。\n"
                   "Open CASCADE Technology  ·  工程 .agcad  ·  实体交换 STEP\n"
                   "OCCT © Open CASCADE SAS，LGPL 2.1 及 OCCT 例外条款。");
           });

    auto *bar = toolsBar_ = addToolBar("常用工具");
    bar->setObjectName("cadTools");
    bar->setMovable(false);
    bar->toggleViewAction()->setVisible(false);
    bar->setIconSize(QSize(24, 24));
    bar->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    // 按 ID 复用菜单里的 QAction，让工具栏同步使用相同的快捷键和启用状态。
    // 参数 ids 为这一组的动作标识。
    auto group = [&](std::initializer_list<const char *> ids)
    {
        if (!bar->actions().isEmpty())
            bar->addSeparator();
        for (const auto *id : ids)
            bar->addAction(actions_->get(id));
    };
    group({"new", "open", "save", "copy"});
    group({"undo", "redo"});
    group({"select", "line", "pline", "circle", "arc", "rect"});
    group({"move", "duplicate", "rotate", "offset", "trim", "erase"});
    // 工程工具在宽屏上提供一键展开入口，窄屏仍可通过对应菜单访问。
    auto *more = bar->addAction(icon(Glyph::Dimension), "制图");
    more->setObjectName("draftingMenu");
    auto *menu = new QMenu(bar);
    for (const auto *id :
         std::initializer_list<const char *>{"dimlinear", "dimvertical", "dimaligned", "dimradius", "dimdiameter", "text", "textedit", nullptr,
                                             "block", "blocks", nullptr, "mirror", "array", "polar", "extend", "fillet"})
    {
        if (id)
            menu->addAction(actions_->get(id));
        else
            menu->addSeparator();
    }
    more->setMenu(menu);
    if (auto *button = qobject_cast<QToolButton *>(bar->widgetForAction(more)))
        button->setPopupMode(QToolButton::InstantPopup);
    auto *modeling = bar->addAction(icon(Glyph::Block), "三维");
    modeling->setObjectName("spatialTools");
    modeling->setMenu(spatial);
    if (auto *button = qobject_cast<QToolButton *>(bar->widgetForAction(modeling)))
        button->setPopupMode(QToolButton::InstantPopup);
    group({"extents"});
    group({"assistant", "pythonConsole", "run", "recorder", "plugins"});

    auto *space = new QWidget;
    space->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    bar->addWidget(space);
    auto *switcher = new QWidget;
    auto *layerLayout = new QHBoxLayout(switcher);
    layerLayout->setContentsMargins(0, 0, 0, 0);
    auto *layerLabel = new QLabel("绘制层");
    layerLabel->setObjectName("muted");
    layerLayout->addWidget(layerLabel);
    currentLayer_ = new QComboBox;
    currentLayer_->setObjectName("currentLayer");
    currentLayer_->setAccessibleName("当前绘制图层");
    currentLayer_->setFixedWidth(164);
    currentLayer_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    layerLayout->addWidget(currentLayer_);
    bar->addWidget(switcher);
    // 工具栏与图层面板共享文档图层顺序。activated 只响应用户操作，刷新列表不会切换目标层。
    connect(currentLayer_, QOverload<int>::of(&QComboBox::activated), this,
            // 工具栏选中图层后清除筛选，并使用图层面板的选中流程。
            // 参数 index 为工具栏选择的图层索引。
            [this](int index)
            {
                layerFilter_->clear();
                layers_->setCurrentRow(index);
            });
    bar->addSeparator();
    bar->addAction(actions_->get("help"));
    for (auto *toggle : {grid_, ortho_, snap_})
    {
        auto *button = new QToolButton;
        button->setDefaultAction(toggle);
        button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        button->setIconSize(QSize(16, 16));
        statusBar()->addPermanentWidget(button);
    }
    updateToolDensity();
}

/// 窗口尺寸变化后，按可用宽度调整工具栏。
/// @param event Qt 尺寸变化事件。
void Workspace::resizeEvent(QResizeEvent *event)
{
    QMainWindow::resizeEvent(event);
    if (toolsBar_)
        updateToolDensity();
}

/// 按窗口宽度调整常用工具的文字、图标和可见性。
void Workspace::updateToolDensity()
{
    // 直接收紧整组按钮，避免窄屏下“保存副本”等文字被截断、图层标签与下拉框分离。
    const bool compact = width() < 1280;
    toolsBar_->findChild<QAction *>("draftingMenu")->setVisible(!compact);
    toolsBar_->findChild<QAction *>("spatialTools")->setVisible(width() >= 1380);
    const auto style = compact ? Qt::ToolButtonIconOnly : Qt::ToolButtonTextUnderIcon;
    if (toolsBar_->toolButtonStyle() == style && !toolsBar_->styleSheet().isEmpty())
        return;
    toolsBar_->setToolButtonStyle(style);
    toolsBar_->setIconSize(compact ? QSize(21, 21) : QSize(24, 24));
    currentLayer_->setFixedWidth(compact ? 134 : 164);
    toolsBar_->setStyleSheet(compact ? "QToolBar QToolButton { min-width:20px; padding:4px 2px; } QToolBar::separator { margin:2px; }"
                                     : "QToolBar QToolButton { min-width:30px; padding:4px 3px; } QToolBar::separator { margin:4px; }");
}

/// 按当前图纸、可撤销状态和选集更新界面动作。
void Workspace::syncActions()
{
    auto *page = current();
    const bool selected = page && !page->session.selection().empty();
    actions_->get("shade")->setEnabled(page != nullptr);
    for (const auto id : {"mode2d", "mode3d"})
        actions_->get(id)->setEnabled(page != nullptr);
    actions_->get("mode2d")->setChecked(page && !page->spatialMode());
    actions_->get("mode3d")->setChecked(page && page->spatialMode());
    actions_->get("zoomSelection")->setEnabled(selected);
    for (const auto id : {"isolateObjects", "hideObjects"})
        actions_->get(id)->setEnabled(selected && page->spatialMode());
    actions_->get("showAll")->setEnabled(page && !page->view.hiddenObjects().empty());
    const bool hasSolids = page && !page->session.busy() &&
                           std::any_of(page->session.model().entities.begin(), page->session.model().entities.end(),
                                       // 检查模型条目是否表示三维实体，供工作区判断动作可用性。
                                       // 参数 item 为模型中的句柄与实体信息。
                                       [](const auto &item) { return std::holds_alternative<SolidInfo>(item.second.geometry); });
    for (auto id : {"step", "faceinfo", "edgeinfo", "vertexinfo"})
        actions_->get(id)->setEnabled(hasSolids);
    for (const auto *id : {"save", "saveAs", "copy", "close", "select", "line", "circle", "pline", "rect", "arc", "extents", "run"})
        actions_->get(id)->setEnabled(page != nullptr);
    for (auto id : {"dimlinear", "dimvertical", "dimaligned", "text", "blocks", "fillet"})
        actions_->get(id)->setEnabled(page != nullptr);
    const auto *item =
        selected && page->session.selection().size() == 1 ? &page->session.model().entities.at(*page->session.selection().begin()) : nullptr;
    for (auto id : {"dimradius", "dimdiameter"})
        actions_->get(id)->setEnabled(item && item->planar() && std::holds_alternative<Circle>(item->geometry));
    actions_->get("textedit")->setEnabled(item && item->planar() && std::holds_alternative<TextLabel>(item->geometry));
    for (auto id : {"move", "duplicate", "rotate", "trim", "mirror", "array", "polar", "extend", "block"})
        actions_->get(id)->setEnabled(selected);
    for (auto id : {"box", "cylinder", "sphere", "iso", "top", "front", "right", "left", "back", "bottom", "wireframe", "hideLines"})
        actions_->get(id)->setEnabled(page != nullptr);
    const bool writableSolid = item && std::holds_alternative<SolidInfo>(item->geometry) && !page->session.model().layers.at(item->layer).locked;
    actions_->get("check3d")->setEnabled(item && std::holds_alternative<SolidInfo>(item->geometry));
    for (auto id : {"edit3d", "rotate3d"})
        actions_->get(id)->setEnabled(writableSolid);
    const auto *profile = item ? std::get_if<Polyline>(&item->geometry) : nullptr;
    actions_->get("extrude")->setEnabled(item && item->planar() && (std::holds_alternative<Circle>(item->geometry) || (profile && profile->closed)));
    const bool pair = selected && page->session.selection().size() == 2 &&
                      std::all_of(page->session.selection().begin(), page->session.selection().end(),
                                  // 检查选中的对象是否为三维实体。
                                  // 参数 id 为选集中的实体句柄。
                                  [&](Handle id) { return std::holds_alternative<SolidInfo>(page->session.model().entities.at(id).geometry); });
    for (auto id : {"unite", "subtract", "intersect", "interfere", "dist3d"})
        actions_->get(id)->setEnabled(pair);
    actions_->get("offset")->setEnabled(selected && page->session.selection().size() == 1);
    actions_->get("erase")->setEnabled(selected);
    actions_->get("undo")->setEnabled(page && page->session.canUndo());
    actions_->get("redo")->setEnabled(page && page->session.canRedo());
    const auto mode = page ? page->tool() : Canvas::Tool::Select;
    for (auto *tool : findChildren<QAction *>())
        if (tool->property("toolMode").isValid() && tool->property("toolMode").toInt() == int(mode))
            tool->setChecked(true);
    currentLayer_->setEnabled(page != nullptr);
    addLayer_->setEnabled(page != nullptr);
}
} // namespace agentcad
