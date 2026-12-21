#include "model.h"
#include "shading.h"
#include "topology.h"
#include <BRepAdaptor_Curve.hxx>
#include <BRepLib.hxx>
#include <GCPnts_QuasiUniformDeflection.hxx>
#include <HLRAlgo_Projector.hxx>
#include <HLRBRep_Algo.hxx>
#include <HLRBRep_HLRToShape.hxx>
#include <QPainter>
#include <QPainterPath>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <agentcad/occt/viewport.h>
#include <cmath>

namespace agentcad::occt
{
namespace
{
/// 提取模型点的二维坐标，供草图路径绘制。
/// @param p 原模型点。
QPointF xy(Point3d p)
{
    return {p.x, p.y};
}

/// 把定高文字转换为路径并追加到绘制对象。
/// @param path 接收文字轮廓的路径。
/// @param at 文字插入点。
/// @param text 要绘制的正文。
/// @param height 模型文字高度。
/// @param radians 旋转角，单位为弧度。
void label(QPainterPath &path, QPointF at, const QString &text, double height, double radians = 0)
{
    QFont font("Microsoft YaHei UI");
    font.setPixelSize(100);
    QPainterPath glyphs;
    glyphs.addText(QPointF(), font, text);
    QTransform tr;
    tr.translate(at.x(), at.y());
    tr.rotateRadians(radians);
    tr.scale(height / 100, -height / 100);
    path.addPath(tr.map(glyphs));
}

/// 按实体类型生成二维绘制路径，必要时展开块定义。
/// @param item 待绘制的实体快照。
/// @param model 供查找块定义的模型。
QPainterPath draft(const EntityInfo &item, const occt::Model &model)
{
    QPainterPath path;
    std::visit(
        // 把具体的平面几何转换为 Qt 绘制路径。
        // 参数 v 为要转换的平面图元。
        [&](const auto &v)
        {
            using T = std::decay_t<decltype(v)>;
            if constexpr (std::is_same_v<T, Line>)
            {
                path.moveTo(xy(v.start));
                path.lineTo(xy(v.end));
            }
            else if constexpr (std::is_same_v<T, Circle>)
                path.addEllipse(xy(v.center), v.radius, v.radius);
            else if constexpr (std::is_same_v<T, Arc>)
            {
                path.moveTo(xy(arcPoint(v, 0)));
                path.arcTo(v.center.x - v.radius, v.center.y - v.radius, 2 * v.radius, 2 * v.radius, -v.start * 180 / pi, -v.sweep * 180 / pi);
            }
            else if constexpr (std::is_same_v<T, Polyline>)
            {
                path.moveTo(xy(v.points.front()));
                for (size_t i = 1; i < v.points.size(); ++i)
                    path.lineTo(xy(v.points[i]));
                if (v.closed)
                    path.closeSubpath();
            }
            else if constexpr (std::is_same_v<T, TextLabel>)
                label(path, xy(v.position), QString::fromStdWString(v.content), v.height, v.rotation);
            else if constexpr (std::is_same_v<T, Dimension>)
            {
                auto a = xy(v.first), b = xy(v.second), location = xy(v.location);
                auto axis = (b - a) / QLineF(a, b).length();
                QString prefix;
                if (v.kind == DimensionKind::Linear || v.kind == DimensionKind::Aligned)
                {
                    if (v.kind == DimensionKind::Linear)
                        axis = {std::cos(v.rotation), std::sin(v.rotation)};
                    // 绘制端点到尺寸线的延伸线，并返回投影端点。
                    // 参数 p 为延伸线起点的屏幕位置。
                    auto extension = [&](QPointF p)
                    {
                        auto q = location + axis * QPointF::dotProduct(p - location, axis);
                        path.moveTo(p);
                        path.lineTo(q);
                        return q;
                    };
                    a = extension(a);
                    b = extension(b);
                }
                else
                {
                    const bool diameter = v.kind == DimensionKind::Diameter;
                    if (diameter)
                        a += a - b;
                    prefix = diameter ? "Ø" : "R";
                    path.moveTo(b);
                    path.lineTo(b + axis * v.leader);
                }
                path.moveTo(a);
                path.lineTo(b);
                auto tangent = (b - a) / QLineF(a, b).length();
                QPointF normal(-tangent.y(), tangent.x());
                const double size = std::min(2.5, v.measurement() * .15);
                for (auto p : {a, b})
                {
                    auto tail = p + (p == a ? size : -size) * tangent;
                    path.moveTo(tail + normal * size * .24);
                    path.lineTo(p);
                    path.lineTo(tail - normal * size * .24);
                }
                label(path, (a + b) / 2 + normal * (size * .4), prefix + QString::number(v.measurement(), 'g', 6), size);
            }
            else if constexpr (std::is_same_v<T, BlockInstance>)
            {
                const auto &block = model.data.blocks.at(v.name);
                QTransform tr;
                tr.translate(v.position.x, v.position.y);
                tr.rotateRadians(v.rotation);
                tr.scale(v.scale.x, v.scale.y);
                tr.translate(-block.origin.x, -block.origin.y);
                for (const auto &member : model.definitions.at(block.handle))
                {
                    const auto &layer = model.data.layers.at(member.layer);
                    if (member.visible && !layer.off && !layer.frozen)
                        path.addPath(tr.map(draft(member, model)));
                }
            }
        },
        item.geometry);
    return path;
}

using Paths = std::map<Handle, QPainterPath>;

// HLR 返回投影平面上的边。曲线按弦偏差离散显示，文件和建模操作始终使用原始 B-Rep。
/// 将 OCCT 投影轮廓的边离散为绘制路径。
/// @param path 接收曲线样本的路径。
/// @param contours 包含轮廓边的投影拓扑。
/// @param tolerance 离散时使用的弦偏差。
void edges(QPainterPath &path, const TopoDS_Shape &contours, double tolerance)
{
    if (contours.IsNull())
        return;
    BRepLib::BuildCurves3d(contours);
    for (TopExp_Explorer it(contours, TopAbs_EDGE); it.More(); it.Next())
    {
        BRepAdaptor_Curve curve(TopoDS::Edge(it.Current()));
        GCPnts_QuasiUniformDeflection sampler(curve, tolerance, GeomAbs_C0);
        if (!sampler.IsDone())
            throw std::runtime_error("无法离散实体轮廓");
        for (int i = 1; i <= sampler.NbPoints(); ++i)
        {
            auto p = sampler.Value(i);
            if (i == 1)
                path.moveTo(p.X(), -p.Y());
            else
                path.lineTo(p.X(), -p.Y());
        }
    }
}

/// 生成空间实体在当前观察方向下的轮廓。
/// @param paths 接收各实体轮廓的路径表。
/// @param model 已提交的模型。
/// @param angles 相机朝向。
/// @param hidden 是否仅取可见边。
/// @param excluded 临时隐藏的对象不能参与遮挡计算，否则会留下空洞。
void projectBodies(Paths &paths, const occt::Model &model, ViewAngles angles, bool hidden, const std::set<Handle> &excluded)
{
    if (model.shapes.empty())
        return;
    auto eye = angles.eyeDirection();
    gp_Ax2 axes(gp::Origin(), gp_Dir(eye.x, eye.y, eye.z), gp_Dir(std::cos(angles.azimuth), std::sin(angles.azimuth), 0));
    opencascade::handle<HLRBRep_Algo> hlr = new HLRBRep_Algo;
    hlr->Projector(HLRAlgo_Projector(axes));
    bool any = false;
    for (const auto &[id, s] : model.shapes)
        if (model.data.visible(id) && !excluded.count(id))
        {
            hlr->Add(s);
            any = true;
        }
    if (!any)
        return;
    hlr->Update();
    if (hidden)
        hlr->Hide();
    else
        hlr->ShowAll();
    HLRBRep_HLRToShape result(hlr);
    for (const auto &[id, s] : model.shapes)
    {
        if (!model.data.visible(id) || excluded.count(id))
            continue;
        auto &path = paths[id];
        const auto &b = *std::get<SolidInfo>(model.data.entities.at(id).geometry).extents;
        const double tol = std::max({b.maximum.x - b.minimum.x, b.maximum.y - b.minimum.y, b.maximum.z - b.minimum.z}) * 0.0001;
        edges(path, result.VCompound(s), tol);
        edges(path, result.Rg1LineVCompound(s), tol);
        edges(path, result.OutLineVCompound(s), tol);
    }
}
} // namespace

struct Viewport::Impl
{
    std::shared_ptr<const Scene> scene;
    int width = 1, height = 1;
    double scale = 2;
    ViewAngles angles{};
    Point3d target{50, 35, 0};
    bool hidden = false, shaded = false;
    std::set<Handle> excluded;
    occt::SurfaceRenderer surface;
    Paths paths;
    std::weak_ptr<const occt::Model> cached;

    /// 把世界坐标投影到相机的二维平面。
    /// @param p 待投影模型点。
    QPointF camera(Point3d p) const
    {
        auto up = angles.upDirection();
        return {std::cos(angles.azimuth) * p.x + std::sin(angles.azimuth) * p.y, -(up.x * p.x + up.y * p.y + up.z * p.z)};
    }

    /// 计算从相机平面坐标到物理屏幕像素的变换。
    QTransform screen() const
    {
        const auto center = QPointF(width / 2., height / 2.) - camera(target) * scale;
        return QTransform(scale, 0, 0, scale, center.x(), center.y());
    }

    // 相机右向与上向正交，直接在屏幕平面反投影。正视和侧视时也无需与 XY 平面求交。
    /// 从相机平面向量恢复与视线垂直的世界位移。
    /// @param offset 相机平面上的二维偏移。
    Vector3d displacement(QPointF offset) const
    {
        const auto up = angles.upDirection();
        return {std::cos(angles.azimuth) * offset.x() - up.x * offset.y(), std::sin(angles.azimuth) * offset.x() - up.y * offset.y(),
                -up.z * offset.y()};
    }

    /// 按相机平面偏移移动观察目标。
    /// @param offset 相机平面上的偏移量。
    void shift(QPointF offset)
    {
        const auto delta = displacement(offset);
        target.x += delta.x;
        target.y += delta.y;
        target.z += delta.z;
    }

    /// 按当前模型和相机重建绘制路径与必要的拾取缓存。
    /// @param preview 是否只计算环绕预览。
    void refresh(bool preview = false)
    {
        scene->check();
        if (!preview && cached.lock() == scene->model)
            return;
        surface.invalidate();
        cached.reset();
        paths.clear();
        const auto &model = *scene->model;
        const auto x = camera({1, 0}), y = camera({0, 1});
        QTransform tr(x.x(), x.y(), y.x(), y.y(), 0, 0);
        for (const auto &[id, e] : model.data.entities)
            if (model.data.visible(id) && !excluded.count(id) && !model.shapes.count(id))
                paths[id] = tr.map(draft(e, model));
        // 预览帧不参与命中测试，也不能冒充当前相机的精确投影缓存。
        if (preview)
            return;
        // 精确帧补齐空间实体轮廓，这些路径会在绘制、框选与拾取时复用。
        // 经 OCCT 入口投影实体轮廓，按当前视图模式处理隐藏线。
        occt::invoke([&] { projectBodies(paths, model, angles, hidden || shaded, excluded); });
        cached = scene->model;
    }
};

/// 创建视口并订阅文档的已提交场景。
/// @param document 视口订阅的文档。
Viewport::Viewport(const Document &document) : impl_(std::make_unique<Impl>())
{
    impl_->scene = document.scene();
}

/// 释放视口的相机、缓存和场景引用。
Viewport::~Viewport() = default;

/// 更新视口尺寸并使像素拾取缓存失效。
/// @param w 物理像素宽度。
/// @param h 物理像素高度。
void Viewport::resize(int w, int h)
{
    impl_->scene->check();
    if (w < 1 || h < 1 || qint64(w) * h > 64000000)
        throw std::invalid_argument("视口尺寸无效");
    if (impl_->width == w && impl_->height == h)
        return;
    impl_->surface.invalidate();
    impl_->width = w;
    impl_->height = h;
}

/// 设置正交相机朝向和消隐模式。
/// @param angles 新相机朝向。
/// @param hidden 是否隐藏被遮挡的轮廓线。
void Viewport::orient(ViewAngles angles, bool hidden)
{
    impl_->scene->check();
    impl_->angles = angles.orbit(0, 0);
    impl_->hidden = hidden;
    impl_->cached.reset();
}

/// 切换实体着色，并使依赖渲染模式的缓存失效。
/// @param enabled 是否启用着色。
void Viewport::setShaded(bool enabled)
{
    impl_->scene->check();
    if (impl_->shaded == enabled)
        return;
    impl_->shaded = enabled;
    impl_->cached.reset();
}

void Viewport::setHiddenObjects(std::set<Handle> handles)
{
    auto &v = *impl_;
    v.scene->check();
    if (v.excluded == handles)
        return;
    v.excluded = std::move(handles);
    v.cached.reset();
    v.surface.invalidate();
}

const std::set<Handle> &Viewport::hiddenObjects() const
{
    impl_->scene->check();
    return impl_->excluded;
}

void Viewport::fit()
{
    fitVisible(nullptr);
}

void Viewport::fitSelection(const std::set<Handle> &selection)
{
    if (selection.empty())
        throw std::invalid_argument("请先选择要聚焦的对象");
    fitVisible(&selection);
}

void Viewport::fitVisible(const std::set<Handle> *selection)
{
    auto &v = *impl_;
    v.refresh();
    QRectF box;
    std::optional<Bounds3d> total;
    const auto &model = *v.scene->model;
    for (const auto &[id, path] : v.paths)
    {
        if (selection && !selection->count(id))
            continue;
        if (const auto *body = std::get_if<SolidInfo>(&model.data.entities.at(id).geometry); body && body->extents)
        {
            const auto &bounds = *body->extents;
            if (total)
                total->include(bounds);
            else
                total = bounds;
            // 选中实体可能被其他零件完全遮住。使用三维范围，避免仅放大一段可见边。
            if (selection)
            {
                const auto a = bounds.minimum, b = bounds.maximum;
                QPolygonF corners;
                for (int i = 0; i < 8; ++i)
                    corners << v.camera({i & 1 ? b.x : a.x, i & 2 ? b.y : a.y, i & 4 ? b.z : a.z});
                box |= corners.boundingRect();
                continue;
            }
        }
        if (!path.isEmpty())
            box |= path.boundingRect().adjusted(-1e-8, -1e-8, 1e-8, 1e-8);
    }
    if (box.isEmpty())
    {
        if (selection)
            throw std::invalid_argument("选集在当前视图中没有可聚焦的对象");
        return;
    }
    v.surface.invalidate();
    if (total)
        v.target = total->center();
    v.shift(box.center() - v.camera(v.target));
    v.scale = std::clamp(.84 * std::min(v.width / box.width(), v.height / box.height()), 1e-12, 1e12);
}

/// 用屏幕拖动量平移相机。
/// @param delta 物理像素偏移。
void Viewport::pan(QPointF delta)
{
    impl_->scene->check();
    impl_->surface.invalidate();
    impl_->shift(-delta / impl_->scale);
}

/// 以指定屏幕点为锚点改变相机缩放。
/// @param anchor 物理像素中的缩放锚点。
/// @param factor 正缩放倍数。
void Viewport::zoomAt(QPointF anchor, double factor)
{
    auto &v = *impl_;
    v.scene->check();
    if (!std::isfinite(factor) || factor <= 0)
        throw std::invalid_argument("视口缩放比例无效");
    v.surface.invalidate();
    // 用缩放前后的反投影差移动相机，让光标下的模型点留在同一屏幕位置。
    auto at = v.screen().inverted().map(anchor);
    v.scale = std::clamp(v.scale * factor, 1e-12, 1e12);
    v.shift(at - v.screen().inverted().map(anchor));
}

/// 返回当前相机目标和缩放比例。
Framing Viewport::framing() const
{
    impl_->scene->check();
    return {impl_->target, impl_->scale};
}

/// 用给定取景状态恢复相机目标和比例。
/// @param frame 此前保存的取景。
void Viewport::restore(Framing frame)
{
    impl_->scene->check();
    validateDisplacement({frame.target.x, frame.target.y, frame.target.z});
    if (!std::isfinite(frame.scale) || frame.scale < 1e-12 || frame.scale > 1e12)
        throw std::invalid_argument("视口比例无效");
    impl_->target = frame.target;
    impl_->scale = frame.scale;
    impl_->surface.invalidate();
}

/// 将物理像素位移换算成相机平面中的世界位移。
/// @param pixels 屏幕像素位移。
Vector3d Viewport::screenDisplacement(QPointF pixels) const
{
    impl_->scene->check();
    return impl_->displacement(pixels / impl_->scale);
}

/// 计算世界向量在屏幕上的位移分量。
/// @param delta 待投影的空间位移。
QPointF Viewport::projectVector(Vector3d delta) const
{
    impl_->scene->check();
    return impl_->camera({delta.x, delta.y, delta.z}) * impl_->scale;
}

/// 取得实体在屏幕坐标下的轮廓路径。
/// @param id 待查询实体句柄。
QPainterPath Viewport::outline(Handle id) const
{
    impl_->refresh();
    const auto item = impl_->paths.find(id);
    return item == impl_->paths.end() ? QPainterPath{} : impl_->screen().map(item->second);
}

/// 在给定像素附近拾取明确的实体目标。
/// @param pixel 设备像素坐标。
/// @param radius 拾取范围，单位为物理像素。
std::optional<Handle> Viewport::pick(QPoint pixel, int radius) const
{
    // 着色视图优先拾取最前面的表面。线框附近仅有一个明确目标时才允许直接编辑。
    if (auto id = surfaceAt(pixel))
        return id;
    const QPoint pad(radius, radius);
    const auto ids = select(pixel - pad, pixel + pad, true);
    return ids.size() == 1 ? std::optional<Handle>(ids.front()) : std::nullopt;
}

/// 查询指定像素处最靠近观察者的着色面所属实体。
/// @param pixel 物理像素坐标。
std::optional<Handle> Viewport::surfaceAt(QPoint pixel) const
{
    impl_->refresh();
    if (impl_->shaded)
    {
        auto owners = impl_->surface.hits(QRect(pixel, QSize(1, 1)));
        if (!owners.empty())
            return *owners.begin();
    }
    return {};
}

std::optional<TopologyHit> Viewport::inspectAt(QPoint pixel, PickKind kind, int radius) const
{
    auto &v = *impl_;
    v.refresh();
    if (!v.shaded || radius < 0 || radius > 64 || !QRect(0, 0, v.width, v.height).contains(pixel))
        return {};
    const auto sample = v.surface.nearestPixel(pixel, kind == PickKind::Face ? 0 : radius);
    if (!sample)
        return {};
    const auto id = surfaceAt(*sample);
    if (!id)
        return {};
    // 对齐着色器采样的像素中心。沿相机平面反投影，侧视时同样可用。
    const auto unproject = [&](QPoint p)
    {
        const auto offset = QPointF(p) + QPointF(.5, .5) - QPointF(v.width / 2., v.height / 2.);
        const auto d = v.displacement(offset / v.scale);
        return Point3d{v.target.x + d.x, v.target.y + d.y, v.target.z + d.z};
    };
    const PickRay ray{unproject(*sample), unproject(pixel), v.angles.eyeDirection(), radius / v.scale};
    return invoke([&] { return queryTopology(v.scene->model->shapes.at(*id), *id, kind, ray); });
}

/// 将一个模型点投影到设备像素坐标。
/// @param p 待投影模型点。
QPointF Viewport::project(Point3d p) const
{
    impl_->scene->check();
    return impl_->screen().map(impl_->camera(p));
}

/// 将像素位置反投影到世界 XY 平面。
/// @param pixel 设备像素位置。
Point3d Viewport::onPlane(QPointF pixel) const
{
    auto &v = *impl_;
    v.scene->check();
    auto p = v.screen().inverted().map(pixel);
    const auto pitch = std::sin(v.angles.elevation), c = std::cos(v.angles.azimuth), s = std::sin(v.angles.azimuth);
    if (std::abs(pitch) < 1e-14)
        throw std::runtime_error("当前视线与绘图平面平行，请切回俯视图");
    return {c * p.x() + s * p.y() / pitch, s * p.x() - c * p.y() / pitch, 0};
}

/// 按当前相机生成完整视口帧及拾取信息。
QImage Viewport::render()
{
    return renderFrame(false);
}

/// 生成供环绕手势使用的轻量预览帧。
QImage Viewport::renderOrbitPreview()
{
    return renderFrame(true);
}

/// 同步模型投影并绘制当前视口图像。
/// @param preview 是否使用只供环绕显示的预览路径。
QImage Viewport::renderFrame(bool preview)
{
    auto &v = *impl_;
    v.refresh(preview);
    // 拖动期间限制光栅化像素数。缩小绘制目标而不改变物理视口，松开时相机中心不跳变。
    const double factor = preview ? std::min(1., 900. / std::max(v.width, v.height)) : 1.;
    const QSize size(std::max(1, qRound(v.width * factor)), std::max(1, qRound(v.height * factor)));
    const auto screen = v.screen() * QTransform::fromScale(double(size.width()) / v.width, double(size.height()) / v.height);
    QImage image(size, QImage::Format_RGB32);
    if (image.isNull())
        throw std::runtime_error("无法分配视口图像");
    image.fill(QColor(24, 33, 45));
    if ((v.shaded || preview) && !v.scene->model->shapes.empty())
        // 用当前视角将实体面网格绘制到离屏图像。
        occt::invoke([&] { v.surface.draw(image, v.scene->model, v.angles, screen, v.excluded); });
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setTransform(screen);
    for (const auto &[id, path] : v.paths)
    {
        const auto &e = v.scene->model->data.entities.at(id);
        const auto color = v.scene->model->data.layers.at(e.layer).locked ? QColor(153, 176, 195) : QColor(227, 237, 247);
        painter.setPen(QPen(color, 0));
        painter.setBrush(std::holds_alternative<TextLabel>(e.geometry) ? QBrush(color) : QBrush(Qt::NoBrush));
        painter.drawPath(path);
    }
    painter.end();
    return image;
}

/// 按给定屏幕矩形和包含规则返回选择对象。
/// @param from 矩形起始角的物理像素坐标。
/// @param to 对角的物理像素坐标。
/// @param crossing 是否接收与框相交的对象。
std::vector<Handle> Viewport::select(QPoint from, QPoint to, bool crossing) const
{
    auto &v = *impl_;
    v.refresh();
    const auto rect = v.screen().inverted().mapRect(QRectF(QRect(from, to).normalized()));
    std::vector<Handle> result;
    const auto hits = crossing && v.shaded ? v.surface.hits(QRect(from, to).normalized()) : std::set<Handle>{};
    QPainterPathStroker stroker;
    stroker.setWidth(1. / v.scale);
    for (const auto &[id, path] : v.paths)
    {
        if (hits.count(id))
        {
            result.push_back(id);
            continue;
        }
        if (path.isEmpty())
            continue;
        auto bounds = path.boundingRect().adjusted(-.01 / v.scale, -.01 / v.scale, .01 / v.scale, .01 / v.scale);
        if (rect.contains(bounds) || (crossing && rect.intersects(bounds) && stroker.createStroke(path).intersects(rect)))
            result.push_back(id);
    }
    return result;
}
} // namespace agentcad::occt
