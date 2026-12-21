#pragma once
#include <QImage>
#include <QPainterPath>
#include <QPointF>
#include <agentcad/occt/document.h>
#include <set>

namespace agentcad::occt
{
// 视口位置与比例仅属于相机。二维和三维各自保存取景，不写入图纸或编辑历史。
struct Framing
{
    Point3d target;
    double scale = 1;
};

enum class PickKind
{
    Face,
    Edge,
    Vertex
};

// 子形状编号仅在本次模型快照内有效，不能作为编辑句柄保存到工程或脚本。
struct TopologyHit
{
    Handle owner;
    PickKind kind;
    int index;
    Point3d point;
    std::optional<Vector3d> normal;
    std::optional<double> area, length, radius;
    std::vector<Point3d> edgePreview;
};

// 坐标均为物理像素，原点在左上角。DPI 转换由窗口边界完成。
class Viewport final
{
public:
    /// 创建视口并订阅文档的已提交场景。
    /// @param document 视口订阅的文档。
    explicit Viewport(const Document &document);
    /// 释放视口的相机、缓存和场景引用。
    ~Viewport();
    /// 禁止复制持有自身缓存和相机状态的视口。
    /// 第 1 个参数为尝试复制的视口。
    Viewport(const Viewport &) = delete;
    /// 禁止通过赋值复制另一视口的状态。
    /// 第 1 个参数为尝试赋值的视口。
    Viewport &operator=(const Viewport &) = delete;
    /// 更新视口尺寸并使像素拾取缓存失效。
    /// @param width 物理像素宽度。
    /// @param height 物理像素高度。
    void resize(int width, int height);
    /// 调整相机目标和比例，使可见几何落入视口。
    void fit();
    /// 仅按指定的可见对象取景，空选集或没有可用投影时不改变相机。
    void fitSelection(const std::set<Handle> &selection);
    /// 临时隐藏只属于当前视口，图层和已提交的模型始终保持原样。
    void setHiddenObjects(std::set<Handle> handles);
    [[nodiscard]] const std::set<Handle> &hiddenObjects() const;
    /// 设置正交相机朝向和消隐模式。
    /// @param angles 新相机朝向。
    /// @param hiddenLinesRemoved 是否隐藏被遮挡的轮廓线。
    void orient(ViewAngles angles, bool hiddenLinesRemoved = false);
    /// 切换实体着色，并使依赖渲染模式的缓存失效。
    /// @param enabled 是否启用着色。
    void setShaded(bool enabled);
    /// 以指定屏幕点为锚点改变相机缩放。
    /// @param anchor 物理像素中的缩放锚点。
    /// @param factor 正缩放倍数。
    void zoomAt(QPointF anchor, double factor);
    /// 用屏幕拖动量平移相机。
    /// @param delta 物理像素偏移。
    void pan(QPointF delta);
    /// 返回当前相机目标和缩放比例。
    [[nodiscard]] Framing framing() const;
    /// 用给定取景状态恢复相机目标和比例。
    /// @param frame 此前保存的取景。
    void restore(Framing frame);
    /// 按当前相机生成完整视口帧及拾取信息。
    [[nodiscard]] QImage render();
    // 环绕期间复用三角网格，松开后由 render 重建精确轮廓与拾取数据。
    /// 生成供环绕手势使用的轻量预览帧。
    [[nodiscard]] QImage renderOrbitPreview();
    /// 将物理像素位移换算成相机平面中的世界位移。
    /// @param pixels 屏幕像素位移。
    [[nodiscard]] Vector3d screenDisplacement(QPointF pixels) const;
    /// 计算世界向量在屏幕上的位移分量。
    /// @param delta 待投影的空间位移。
    [[nodiscard]] QPointF projectVector(Vector3d delta) const;
    /// 取得实体在屏幕坐标下的轮廓路径。
    /// @param id 待查询实体句柄。
    [[nodiscard]] QPainterPath outline(Handle id) const;
    /// 在给定像素附近拾取明确的实体目标。
    /// @param pixel 设备像素坐标。
    /// @param radius 拾取范围，单位为物理像素。
    [[nodiscard]] std::optional<Handle> pick(QPoint pixel, int radius) const;
    /// 查询指定像素处最靠近观察者的着色面所属实体。
    /// @param pixel 物理像素坐标。
    [[nodiscard]] std::optional<Handle> surfaceAt(QPoint pixel) const;
    /// 在当前着色帧最前面的实体上查询子形状。半径为边、顶点的物理像素容差。
    [[nodiscard]] std::optional<TopologyHit> inspectAt(QPoint pixel, PickKind kind, int radius) const;
    /// 将一个模型点投影到设备像素坐标。
    /// @param point 待投影模型点。
    [[nodiscard]] QPointF project(Point3d point) const;
    /// 将像素位置反投影到世界 XY 平面。
    /// @param pixel 设备像素位置。
    [[nodiscard]] Point3d onPlane(QPointF pixel) const;
    /// 按给定屏幕矩形和包含规则返回选择对象。
    /// @param from 矩形起始角的物理像素坐标。
    /// @param to 对角的物理像素坐标。
    /// @param crossing 是否接收与框相交的对象。
    [[nodiscard]] std::vector<Handle> select(QPoint from, QPoint to, bool crossing) const;

private:
    /// 空指针表示全图，传入选集时以完整实体范围取景，包括被遮挡部分。
    void fitVisible(const std::set<Handle> *selection);
    /// 同步模型投影并绘制当前视口图像。
    /// @param preview 是否使用只供环绕显示的预览路径。
    QImage renderFrame(bool preview);
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace agentcad::occt
