#pragma once
#include "drawing/move_gesture.h"
#include "drawing/snap_index.h"
#include "workspace/recovery.h"
#include <QStringList>
#include <QTimer>
#include <QUuid>
#include <QWidget>
#include <agentcad/commands/session.h>
#include <agentcad/occt/viewport.h>
#include <functional>
#include <optional>
#include <set>

namespace agentcad
{
namespace ui
{
class ViewBar;
}

// 每个图纸标签有一张画布。画布处理输入和预览，Session 提交编辑，Viewport 投影已提交的场景。
class Canvas final : public QWidget
{
public:
    enum class Tool
    {
        Select,
        Line,
        Circle,
        Polyline,
        Arc,
        Rectangle,
        Copy,
        Rotate,
        Offset,
        Trim,
        Mirror,
        Extend,
        Fillet,
        DimHorizontal,
        DimVertical,
        DimAligned,
        DimRadius,
        DimDiameter,
        Text,
        Block,
        Insert,
        Polar
    };
    /// 为图纸创建命令会话、内核视口和画布交互控件。
    /// @param drawing 移交给会话的图纸文档。
    /// @param name 标签显示名。
    /// @param recovered 是否由恢复快照创建。
    explicit Canvas(std::unique_ptr<occt::Document> drawing, QString name, bool recovered = false);
    std::unique_ptr<RecoverySlot> recovery;
    Session session;
    occt::Viewport view;
    QString title;
    // 文件另存时名称和路径会变化，控制台会话始终绑定当前打开的这一份文档。
    const QString consoleId = QUuid::createUuid().toString(QUuid::WithoutBraces);

    /// 返回当前文档路径的 Qt 字符串。
    QString path() const
    {
        return QString::fromStdWString(session.document().path().native());
    }

    std::function<void()> changed;
    std::function<void()> toolChanged;

    /// 返回画布上当前激活的交互工具。
    Tool tool() const
    {
        return tool_;
    }

    std::function<void(QString)> note;
    std::function<void(QString)> coordinates;
    std::function<void(QString)> typeCommand;
    std::function<std::vector<EntityInfo>(const Edit &)> previewCurve;
    /// 切换画布工具，清理上一个工具的状态并显示下一步提示。
    /// @param tool 要激活的交互工具。
    void activate(Tool tool);
    /// 切换二维鼠标拾取的对象捕捉。
    /// @param enabled 是否启用捕捉。
    void setSnapping(bool enabled);
    /// 切换鼠标绘图的水平或垂直约束。
    /// @param enabled 是否启用正交。
    void setOrtho(bool enabled);

    /// 更新模型栅格和轴线的显示状态。
    /// @param enabled 是否显示制图辅助线。
    void setGuides(bool enabled)
    {
        guides_ = enabled;
        update();
    }

    /// 清空未完成的交互工具输入、拾取点和临时预览。
    void cancelPreview();
    /// 更新助手预览用的二维圆、三维球体或多段线及原半径，随后重绘。
    /// @param circle 可选的圆预览。
    /// @param path 多段线预览。
    /// @param originalRadius 供对比显示的原圆半径。
    /// @param sphere 可选的三维球体预览。
    void setAssistantPreview(std::optional<Circle> circle = {}, Polyline path = {}, double originalRadius = 0,
                             std::optional<Sphere> sphere = {});
    /// 调整取景，使当前助手方案的预览几何可见。
    void locateAssistantPreview();

    /// 判断当前是否使用选择工具之外的交互绘图工具。
    bool drawingTool() const
    {
        return tool_ != Tool::Select;
    }

    /// 根据画布尺寸、相机和文档修订刷新视口像素及交互缓存。
    /// @param fit 是否将相机适配到当前可见图形。
    void refresh(bool fit = false);
    /// 应用给定的标准视图朝向。
    /// @param angles 目标相机方向。
    void setView(ViewAngles angles);
    /// 进入适合查看新实体的三维模式。
    /// @param preset 可选的相机朝向。
    void showSolids(std::optional<ViewAngles> preset = {});

    // CAD 命令和 Python 先在值对象上计算显示变化。脚本失败时直接丢弃，避免污染视口。
    struct ObjectView
    {
        enum class Zoom
        {
            Keep,
            All,
            Selection
        };
        std::set<Handle> excluded;
        Zoom zoom = Zoom::Keep;
    };

    /// 按请求顺序校验当前选集和工作模式，返回待应用的临时显示范围。
    ObjectView planObjectView(const QStringList &commands, bool spatial) const;
    /// 在图纸提交成功后应用临时显示变化，更新拾取、选集和菜单。
    void applyObjectView(ObjectView plan);

    using Measurement = std::variant<SolidInspection, Clearance, occt::TopologyHit>;
    /// 返回与当前选集和模型版本一致的只读测量结果。
    const Measurement *measurement();

    /// 返回画布当前采用二维还是三维工作模式。
    bool spatialMode() const
    {
        return spatial_;
    }

    /// 返回画布当前相机朝向。
    ViewAngles orientation() const
    {
        return angles_;
    }

    /// 判断当前相机是否处在标准 XY 俯视朝向。
    bool topView() const
    {
        return angles_.elevation == pi / 2 && angles_.azimuth == 0;
    }

    /// 分派相机、对话框、交互工具或含完整参数的 CAD 命令。
    /// @param command 命令行原始输入。
    void execute(const QString &command);

    /// 判断画布是否已生成供绘制和拾取使用的视口帧。
    bool ready() const
    {
        return !frame_.isNull();
    }

protected:
    /// 鼠标离开画布时清除悬停状态并刷新临时叠加。
    /// 第 1 个参数为Qt 离开事件。
    void leaveEvent(QEvent *) override;
    /// 失去焦点时取消未完成手势，并交回 Qt 的默认处理。
    /// 第 1 个参数为Qt 焦点事件。
    void focusOutEvent(QFocusEvent *) override;
    /// 画布隐藏时清理临时手势并转发隐藏事件。
    /// 第 1 个参数为Qt 隐藏事件。
    void hideEvent(QHideEvent *) override;
    /// 绘制内核视口图像并叠加选集、工具和临时预览。
    /// 第 1 个参数为Qt 绘制事件，本函数根据当前画布状态绘制。
    void paintEvent(QPaintEvent *) override;
    /// 画布尺寸变化后刷新视口和相关控件位置。
    /// 第 1 个参数为Qt 发送的尺寸变化事件，处理时读取画布当前尺寸。
    void resizeEvent(QResizeEvent *) override;
    /// 按拾取结果处理实体属性编辑或二维图元的双击操作。
    /// 第 1 个参数为包含点击位置和按键状态的鼠标事件。
    void mouseDoubleClickEvent(QMouseEvent *) override;
    /// 在按下时选择当前手势，或为绘图工具接收一个点。
    /// 第 1 个参数为包含按键、位置与修饰键的鼠标事件。
    void mousePressEvent(QMouseEvent *) override;
    /// 在移动时更新正在进行的手势、捕捉信息和临时画面。
    /// 第 1 个参数为包含鼠标当前位置的事件。
    void mouseMoveEvent(QMouseEvent *) override;
    /// 在释放时完成环绕、对象移动或框选。
    /// 第 1 个参数为包含释放按键、位置和修饰键的鼠标事件。
    void mouseReleaseEvent(QMouseEvent *) override;
    /// 用滚轮在光标位置缩放视图。
    /// 第 1 个参数为提供滚动量和锚点位置的事件。
    void wheelEvent(QWheelEvent *) override;
    /// 将画布键盘事件分派到取消、完成绘图或命令输入。
    /// 第 1 个参数为Qt 按键事件。
    void keyPressEvent(QKeyEvent *) override;

private:
    struct MeasurementRecord
    {
        std::size_t revision;
        std::set<Handle> selection;
        Measurement result;
    };

    std::optional<MeasurementRecord> measurement_;
    std::optional<occt::PickKind> inspectionKind_;
    /// 面、边和顶点共用只读拾取模式，交互期间允许继续环绕和平移。
    void beginInspection(occt::PickKind kind);
    void inspectPoint(QPoint cursor);
    QString inspectionPrompt() const;
    static QString inspectionLabel(const occt::TopologyHit &hit);
    /// 执行一次实体检查或两实体间距测量，并通知属性面板与画布。
    void measureSelection(bool distance);
    /// 弹出实体编辑表单，并在确认后一次提交尺寸和位置修改。
    void editSolidDialog();
    /// 处理需要表单输入的制图命令，必要时进入后续点选阶段。
    /// @param token 已标准化的命令词。
    bool draftingDialog(const QString &token);
    /// 展示当前图纸的块定义，并提供插入、改名和删除操作。
    void blockManager();
    /// 拾取满足当前操作约束的二维直线。
    /// @param point 拾取位置的模型坐标。
    /// @param skipBoundaries 是否跳过已作为延伸边界的选中对象。
    Handle pickLine(Point3d point, bool skipBoundaries);
    /// 计算延伸或圆角需要提交的编辑批次。
    /// @param point 延伸端拾取位置或第二条直线保留侧上的点。
    std::vector<Edit> lineEdits(Point3d point);
    /// 按当前标注工具和已选几何构造尺寸数据。
    /// @param point 标注线或引线放置点。
    Dimension dimensionAt(Point3d point) const;
    std::optional<Handle> filletFirst_;
    std::optional<double> filletRadius_;
    TextLabel label_;
    InsertBlock insert_;
    int polarCount_ = 0;
    double polarDegrees_ = 360;
    /// 将画布操作失败的原因报告给上层。
    /// @param e 捕获的业务异常。
    void report(const std::exception &e);
    /// 把逻辑像素转换为绘图点，并按工具应用捕捉和正交。
    /// @param pixel 光标在画布中的逻辑像素位置。
    Point3d pickPoint(QPointF pixel);
    /// 接收交互绘制输入，按工具阶段继续收集参数或提交编辑。
    /// @param point 鼠标或命令行提供的模型坐标。
    /// @param value 可选的精确半径或角度。
    void acceptPoint(Point3d point, std::optional<double> value = {});
    /// 用已积累的点提交多段线并结束当前绘制。
    /// @param closed 是否闭合首尾顶点。
    void finishPolyline(bool closed);
    /// 完成一次交互编辑，并清理预览、更新视图及面板。
    void finishEdit();
    /// 根据当前工具与拾取点构造偏移或修剪编辑。
    /// @param point 表示一侧或待移除区段的模型坐标。
    Edit curveAt(Point3d point);
    /// 为偏移、修剪、延伸或圆角重新计算悬停预览。
    void updateCurvePreview();
    /// 停止曲线预览计时，并清除已有的临时曲线结果。
    void clearCurvePreview();
    QTimer previewTimer_;
    std::vector<EntityInfo> resultPreview_;
    std::optional<Handle> trimTarget_;
    /// 根据当前工具及已输入参数显示下一步操作提示。
    void prompt();
    bool ortho_ = false;
    bool guides_ = true;
    bool snapping_ = true;
    std::optional<SnapIndex> snapIndex_;
    std::size_t snapRevision_ = 0;
    std::optional<SnapHit> hit_;
    QImage frame_;
    Tool tool_ = Tool::Select;
    // 点列和偏移距离只属于当前预览。最后一次确认前，数据库和撤销栈均保持不变。
    std::vector<Point3d> points_;
    std::optional<double> offset_;
    std::optional<Point3d> preview_;
    // 与交互命令隔离。重绘、缩放和平移只改变投影，预览不进入模型、选择集或捕捉索引。
    std::optional<Circle> assistantCircle_;
    std::optional<Sphere> assistantSphere_;
    Polyline assistantPath_;
    double assistantOriginalRadius_ = 0;
    std::optional<QPoint> box_, pan_;
    QPoint cursor_;

    struct Camera
    {
        occt::Framing frame;
        ViewAngles angles;
        bool hidden, shaded;
    };

    // 模式决定工具和交互，朝向仅决定投影。三维俯视仍然允许空间编辑。
    ui::ViewBar *viewBar_ = nullptr;
    bool spatial_ = false;
    std::optional<Camera> planCamera_, spaceCamera_;
    /// 切换二维与三维画布模式，并处理各自的相机取景。
    /// @param spatial 是否切换到三维。
    /// @param fit 是否执行全图取景。
    /// @param preset 可选的目标相机预设。
    void switchMode(bool spatial, bool fit = false, std::optional<ViewAngles> preset = {});
    /// 把当前朝向和显示模式应用到内核视口。
    /// @param fit 是否重新计算全图取景。
    void applyCamera(bool fit);
    /// 将相机模式、显示样式和画布宽度同步给视图栏。
    void syncViewBar();
    /// 处理视图、工作模式与显示样式相关的命令。
    /// @param token 已转为大写的命令文本。
    bool viewCommand(const QString &token);

    struct Orbit
    {
        Qt::MouseButton button;
        QPoint start;
        ViewAngles original;
        occt::Framing frame;
        std::optional<Point3d> pivot = {};
        QPointF anchor = {};
        bool moved = false;
        bool enteredSpace = false;
        bool pendingFrame = false;
    };

    std::optional<Orbit> orbit_;
    std::optional<MoveGesture> move_;
    /// 根据指针相对按下点的位移更新环绕预览。
    /// @param position 鼠标当前位置的逻辑像素。
    void updateOrbit(QPoint position);
    /// 清除平移、框选、移动或环绕手势并恢复必要的视口状态。
    void cancelGesture();
    ViewAngles angles_;
    bool hidden_ = false, shaded_ = false;
    bool initial_ = true;
};
} // namespace agentcad
