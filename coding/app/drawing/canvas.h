#pragma once
#include "drawing/move_gesture.h"
#include "drawing/snap_index.h"
#include "workspace/recovery.h"
#include <QTimer>
#include <QUuid>
#include <QWidget>
#include <agentcad/commands/session.h>
#include <agentcad/occt/viewport.h>
#include <functional>
#include <optional>

namespace agentcad
{
namespace ui
{
class ViewBar;
}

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
    explicit Canvas(std::unique_ptr<occt::Document> drawing, QString name, bool recovered = false);
    std::unique_ptr<RecoverySlot> recovery;
    Session session;
    occt::Viewport view;
    QString title;
    // 文件另存时名称和路径会变化，控制台会话始终绑定当前打开的这一份文档。
    const QString consoleId = QUuid::createUuid().toString(QUuid::WithoutBraces);

    QString path() const
    {
        return QString::fromStdWString(session.document().path().native());
    }

    std::function<void()> changed;
    std::function<void()> toolChanged;

    Tool tool() const
    {
        return tool_;
    }

    std::function<void(QString)> note;
    std::function<void(QString)> coordinates;
    std::function<void(QString)> typeCommand;
    std::function<std::vector<EntityInfo>(const Edit &)> previewCurve;
    void activate(Tool tool);
    void setSnapping(bool enabled);
    void setOrtho(bool enabled);

    void setGuides(bool enabled)
    {
        guides_ = enabled;
        update();
    }

    void cancelPreview();
    void setAssistantPreview(std::optional<Circle> circle = {}, Polyline path = {}, double originalRadius = 0);
    void locateAssistantPreview();

    bool drawingTool() const
    {
        return tool_ != Tool::Select;
    }

    void refresh(bool fit = false);
    void setView(ViewAngles angles);
    void showSolids(std::optional<ViewAngles> preset = {});

    bool spatialMode() const
    {
        return spatial_;
    }

    ViewAngles orientation() const
    {
        return angles_;
    }

    bool topView() const
    {
        return angles_.elevation == pi / 2 && angles_.azimuth == 0;
    }

    void execute(const QString &command);

    bool ready() const
    {
        return !frame_.isNull();
    }

protected:
    void leaveEvent(QEvent *) override;
    void focusOutEvent(QFocusEvent *) override;
    void hideEvent(QHideEvent *) override;
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void mouseDoubleClickEvent(QMouseEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void wheelEvent(QWheelEvent *) override;
    void keyPressEvent(QKeyEvent *) override;

private:
    void editSolidDialog();
    bool draftingDialog(const QString &token);
    void blockManager();
    Handle pickLine(Point3d point, bool skipBoundaries);
    std::vector<Edit> lineEdits(Point3d point);
    Dimension dimensionAt(Point3d point) const;
    std::optional<Handle> filletFirst_;
    std::optional<double> filletRadius_;
    TextLabel label_;
    InsertBlock insert_;
    int polarCount_ = 0;
    double polarDegrees_ = 360;
    void report(const std::exception &e);
    Point3d pickPoint(QPointF pixel);
    void acceptPoint(Point3d point, std::optional<double> value = {});
    void finishPolyline(bool closed);
    void finishEdit();
    Edit curveAt(Point3d point);
    void updateCurvePreview();
    void clearCurvePreview();
    QTimer previewTimer_;
    std::vector<EntityInfo> resultPreview_;
    std::optional<Handle> trimTarget_;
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
    void switchMode(bool spatial, bool fit = false, std::optional<ViewAngles> preset = {});
    void applyCamera(bool fit);
    void syncViewBar();
    bool viewCommand(const QString &token);
    bool showViewCube() const;

    struct Orbit
    {
        Qt::MouseButton button;
        QPoint start;
        ViewAngles original;
        QString face;
        bool moved = false;
        bool enteredSpace = false;
        bool pendingFrame = false;
    };

    std::optional<Orbit> orbit_;
    std::optional<MoveGesture> move_;
    void updateOrbit(QPoint position);
    void cancelGesture();
    std::optional<std::size_t> spatialRevision_;
    bool visibleSolid_ = false;
    ViewAngles angles_;
    bool hidden_ = false, shaded_ = false;
    bool initial_ = true;
};
} // namespace agentcad
