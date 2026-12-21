#include "model.h"
#include "shading.h"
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
QPointF xy(Point3d p)
{
    return {p.x, p.y};
}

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

QPainterPath draft(const EntityInfo &item, const occt::Model &model)
{
    QPainterPath path;
    std::visit(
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

void projectBodies(Paths &paths, const occt::Model &model, ViewAngles angles, bool hidden)
{
    if (model.shapes.empty())
        return;
    auto eye = angles.eyeDirection();
    gp_Ax2 axes(gp::Origin(), gp_Dir(eye.x, eye.y, eye.z), gp_Dir(std::cos(angles.azimuth), std::sin(angles.azimuth), 0));
    opencascade::handle<HLRBRep_Algo> hlr = new HLRBRep_Algo;
    hlr->Projector(HLRAlgo_Projector(axes));
    bool any = false;
    for (const auto &[id, s] : model.shapes)
        if (model.data.visible(id))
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
        if (!model.data.visible(id))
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
    occt::SurfaceRenderer surface;
    Paths paths;
    std::weak_ptr<const occt::Model> cached;

    QPointF camera(Point3d p) const
    {
        auto up = angles.upDirection();
        return {std::cos(angles.azimuth) * p.x + std::sin(angles.azimuth) * p.y, -(up.x * p.x + up.y * p.y + up.z * p.z)};
    }

    QTransform screen() const
    {
        const auto center = QPointF(width / 2., height / 2.) - camera(target) * scale;
        return QTransform(scale, 0, 0, scale, center.x(), center.y());
    }

    // 相机右向与上向正交，直接在屏幕平面反投影。正视和侧视时也无需与 XY 平面求交。
    Vector3d displacement(QPointF offset) const
    {
        const auto up = angles.upDirection();
        return {std::cos(angles.azimuth) * offset.x() - up.x * offset.y(), std::sin(angles.azimuth) * offset.x() - up.y * offset.y(),
                -up.z * offset.y()};
    }

    void shift(QPointF offset)
    {
        const auto delta = displacement(offset);
        target.x += delta.x;
        target.y += delta.y;
        target.z += delta.z;
    }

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
            if (model.data.visible(id) && !model.shapes.count(id))
                paths[id] = tr.map(draft(e, model));
        // 预览帧不参与命中测试，也不能冒充当前相机的精确投影缓存。
        if (preview)
            return;
        occt::invoke([&] { projectBodies(paths, model, angles, hidden || shaded); });
        cached = scene->model;
    }
};

Viewport::Viewport(const Document &document) : impl_(std::make_unique<Impl>())
{
    impl_->scene = document.scene();
}

Viewport::~Viewport() = default;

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

void Viewport::orient(ViewAngles angles, bool hidden)
{
    impl_->scene->check();
    impl_->angles = angles.orbit(0, 0);
    impl_->hidden = hidden;
    impl_->cached.reset();
}

void Viewport::setShaded(bool enabled)
{
    impl_->scene->check();
    if (impl_->shaded == enabled)
        return;
    impl_->shaded = enabled;
    impl_->cached.reset();
}

void Viewport::fit()
{
    auto &v = *impl_;
    v.refresh();
    v.surface.invalidate();
    QRectF box;
    for (const auto &[id, path] : v.paths)
        if (!path.isEmpty())
            box |= path.boundingRect().adjusted(-1e-8, -1e-8, 1e-8, 1e-8);
    if (box.isEmpty())
        return;
    // 把旋转中心放在实体的空间中心附近，切换方向后不因大地坐标飞出视野。
    if (!v.scene->model->shapes.empty())
    {
        const auto &m = *v.scene->model;
        std::optional<Bounds3d> total;
        for (const auto &[id, shape] : m.shapes)
            if (m.data.visible(id))
            {
                const auto &bounds = *std::get<SolidInfo>(m.data.entities.at(id).geometry).extents;
                if (total)
                    total->include(bounds);
                else
                    total = bounds;
            }
        if (total)
            v.target = total->center();
    }
    v.shift(box.center() - v.camera(v.target));
    v.scale = std::clamp(.84 * std::min(v.width / box.width(), v.height / box.height()), 1e-12, 1e12);
}

void Viewport::pan(QPointF delta)
{
    impl_->scene->check();
    impl_->surface.invalidate();
    impl_->shift(-delta / impl_->scale);
}

void Viewport::zoomAt(QPointF anchor, double factor)
{
    auto &v = *impl_;
    v.scene->check();
    if (!std::isfinite(factor) || factor <= 0)
        throw std::invalid_argument("视口缩放比例无效");
    v.surface.invalidate();
    auto at = v.screen().inverted().map(anchor);
    v.scale = std::clamp(v.scale * factor, 1e-12, 1e12);
    v.shift(at - v.screen().inverted().map(anchor));
}

Framing Viewport::framing() const
{
    impl_->scene->check();
    return {impl_->target, impl_->scale};
}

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

Vector3d Viewport::screenDisplacement(QPointF pixels) const
{
    impl_->scene->check();
    return impl_->displacement(pixels / impl_->scale);
}

QPointF Viewport::projectVector(Vector3d delta) const
{
    impl_->scene->check();
    return impl_->camera({delta.x, delta.y, delta.z}) * impl_->scale;
}

QPainterPath Viewport::outline(Handle id) const
{
    impl_->refresh();
    const auto item = impl_->paths.find(id);
    return item == impl_->paths.end() ? QPainterPath{} : impl_->screen().map(item->second);
}

std::optional<Handle> Viewport::pick(QPoint pixel, int radius) const
{
    // 着色视图优先拾取最前面的表面。线框附近仅有一个明确目标时才允许直接编辑。
    if (auto id = surfaceAt(pixel))
        return id;
    const QPoint pad(radius, radius);
    const auto ids = select(pixel - pad, pixel + pad, true);
    return ids.size() == 1 ? std::optional<Handle>(ids.front()) : std::nullopt;
}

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

QPointF Viewport::project(Point3d p) const
{
    impl_->scene->check();
    return impl_->screen().map(impl_->camera(p));
}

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

QImage Viewport::render()
{
    return renderFrame(false);
}

QImage Viewport::renderOrbitPreview()
{
    return renderFrame(true);
}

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
        occt::invoke([&] { v.surface.draw(image, v.scene->model, v.angles, screen); });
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
