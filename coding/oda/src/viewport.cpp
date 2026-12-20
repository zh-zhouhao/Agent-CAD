#include "drawing_impl.h"

#include <AbstractViewPE.h>
#include <ColorMapping.h>
#include <DbBlockTableRecord.h>
#include <DbGsManager.h>
#include <Gi/GiRasterImage.h>
#include <GiContextForDbDatabase.h>
#include <Gs/GsSelectionReactor.h>
#include <RxDynamicModule.h>
#include <algorithm>
#include <cmath>
#include <pythonoda/oda/viewport.h>
#include <set>

namespace pythonoda::oda
{
namespace
{
class PickResult final : public OdGsSelectionReactor
{
public:
    explicit PickResult(OdDbObjectId model) : model_(model)
    {
    }

    bool selected(const OdGiDrawableDesc &desc) override
    {
        for (auto *node = &desc; node; node = node->pParent)
        {
            if (!node->persistId)
                continue;
            OdDbObjectId id(node->persistId);
            if (id.isErased())
                continue;
            auto entity = OdDbEntity::cast(id.openObject());
            if (!entity.isNull() && entity->ownerId() == model_)
            {
                handles.insert(static_cast<Handle>(id.getHandle()));
                break;
            }
        }
        return true;
    }

    std::set<Handle> handles;

private:
    OdDbObjectId model_;
};

// 位图设备持有像素内存。转成独立的 QImage 后再交给 Qt，防止下次刷新令窗口持有悬空指针。
QImage copyBitmap(OdGiRasterImage *image)
{
    const auto bits = image->colorDepth();
    const auto format = image->pixelFormat();
    const bool bgr = format.isBGR() || format.isBGRA();
    if ((bits != 24 && bits != 32) || (!bgr && !format.isRGB() && !format.isRGBA()))
        throw std::runtime_error("Unsupported ODA bitmap format " + std::to_string(bits));
    const int w = static_cast<int>(image->pixelWidth());
    const int h = static_cast<int>(image->pixelHeight());
    if (w <= 0 || h <= 0 || image->scanLineSize() < static_cast<unsigned>(w) * bits / 8)
        throw std::runtime_error("Invalid ODA bitmap dimensions");
    QImage output(w, h, QImage::Format_RGB32);
    if (output.isNull())
        throw std::bad_alloc();
    std::vector<OdUInt8> row(image->scanLineSize());
    for (int y = 0; y < h; ++y)
    {
        image->scanLines(row.data(), h - 1 - y, 1);
        auto *pixels = reinterpret_cast<QRgb *>(output.scanLine(y));
        const auto *src = row.data();
        for (int x = 0; x < w; ++x, src += bits / 8)
            pixels[x] = qRgb(src[bgr ? 2 : 0], src[1], src[bgr ? 0 : 2]);
    }
    return output;
}
} // namespace

struct Viewport::Impl
{
    std::shared_ptr<Drawing::Impl> drawing;
    OdGsModulePtr module;
    OdGiContextForDbDatabasePtr context;
    OdGsLayoutHelperPtr device;
    OdGsViewPtr view;

    explicit Impl(std::shared_ptr<Drawing::Impl> state) : drawing(std::move(state))
    {
        drawing->check();
        module = ::odrxDynamicLinker()->loadModule(OdWinBitmapModuleName);
        if (module.isNull())
            throw std::runtime_error("ODA WinBitmap module unavailable");
        auto bitmap = module->createBitmapDevice();
        if (bitmap.isNull())
            throw std::runtime_error("Cannot create ODA bitmap device");
        context = OdGiContextForDbDatabase::createObject();
        context->setDatabase(drawing->db);
        context->enableGsModel(false);
        OdDbBlockTableRecordPtr model = drawing->db->getModelSpaceId().safeOpenObject();
        device = OdDbGsManager::setupLayoutViews(model->getLayoutId(), bitmap, context);
        if (device.isNull() || device->numViews() < 1)
            throw std::runtime_error("Cannot create model viewport");
        const auto background = ODRGB(24, 33, 45);
        device->setLogicalPalette(::odcmAcadDarkPalette(), 256);
        device->setBackgroundColor(background);
        context->setPaletteBackground(background);
        view = device->activeView();
        if (view.isNull())
            throw std::runtime_error("Missing active view");
        view->setMode(OdGsView::k2DOptimized);
    }
};

Viewport::Viewport(Drawing &drawing) : impl_(detail::invokeSdk([&] { return std::make_unique<Impl>(drawing.impl_); }))
{
}

Viewport::~Viewport() = default;

void Viewport::resize(int width, int height)
{
    impl_->drawing->check();
    if (width < 1 || height < 1 || width > 16384 || height > 16384 || static_cast<long long>(width) * height > 64000000)
        throw std::invalid_argument("Invalid viewport dimensions");
    detail::invokeSdk([&] { impl_->device->onSize(OdGsDCRect(OdGsDCPoint(0, height), OdGsDCPoint(width, 0))); });
}

void Viewport::fit()
{
    impl_->drawing->check();
    detail::invokeSdk(
        [&]
        {
            auto &view = impl_->view;
            if (OdAbstractViewPEPtr(view)->zoomExtents(view))
                view->zoom(0.88);
        });
}

void Viewport::orient(ViewAngles angles, bool hiddenLinesRemoved)
{
    impl_->drawing->check();
    angles = angles.orbit(0, 0);
    const auto d = angles.eyeDirection(), up = angles.upDirection();
    detail::invokeSdk(
        [&]
        {
            auto &view = impl_->view;
            const auto target = view->target();
            const double distance = std::max(1.0, (view->position() - target).length());
            const auto eye = target + OdGeVector3d(d.x, d.y, d.z) * distance;
            view->setView(eye, target, OdGeVector3d(up.x, up.y, up.z), view->fieldWidth(), view->fieldHeight(), OdGsView::kParallel);
            const bool top = angles.azimuth == 0 && angles.elevation == pi / 2;
            view->setMode(hiddenLinesRemoved ? OdGsView::kHiddenLine : top ? OdGsView::k2DOptimized : OdGsView::kWireframe);
        });
}

void Viewport::pan(QPointF delta)
{
    impl_->drawing->check();
    detail::invokeSdk(
        [&]
        {
            const auto inverse = (impl_->view->screenMatrix() * impl_->view->projectionMatrix()).inverse();
            auto shift = OdGeVector3d(-delta.x(), -delta.y(), 0).transformBy(inverse);
            impl_->view->dolly(shift);
        });
}

void Viewport::zoomAt(QPointF anchor, double factor)
{
    impl_->drawing->check();
    if (!std::isfinite(factor) || factor <= 0)
        throw std::invalid_argument("Invalid zoom");
    // 用经过相机目标的屏幕平面锚定缩放。正视、右视时射线与 XY 面平行，无法求绘图交点。
    const auto fixed = detail::invokeSdk(
        [&]
        {
            const auto matrix = impl_->view->worldToDeviceMatrix();
            const auto z = impl_->view->target().transformBy(matrix).z;
            const auto world = OdGePoint3d(anchor.x(), anchor.y(), z).transformBy(matrix.inverse());
            return Point3d{world.x, world.y, world.z};
        });
    detail::invokeSdk([&] { impl_->view->zoom(factor); });
    pan(anchor - project(fixed));
}

QImage Viewport::render()
{
    impl_->drawing->check();
    return detail::invokeSdk(
        [&]
        {
            impl_->device->invalidate();
            impl_->device->update();
            OdGiRasterImagePtr raster = impl_->device->properties()->getAt(OD_T("RasterImage"));
            if (raster.isNull())
                throw std::runtime_error("WinBitmap returned no image");
            return copyBitmap(raster);
        });
}

QPointF Viewport::project(Point3d point) const
{
    impl_->drawing->check();
    return detail::invokeSdk(
        [&]
        {
            const auto p = OdGePoint3d(point.x, point.y, point.z).transformBy(impl_->view->worldToDeviceMatrix());
            return QPointF(p.x, p.y);
        });
}

Point3d Viewport::onPlane(QPointF pixel) const
{
    impl_->drawing->check();
    return detail::invokeSdk(
        [&]
        {
            // 在世界坐标系中求射线与 XY 面的交点，不能直接将屏幕深度当成世界高程。
            const auto inverse = impl_->view->worldToDeviceMatrix().inverse();
            const auto a = OdGePoint3d(pixel.x(), pixel.y(), 0).transformBy(inverse);
            const auto b = OdGePoint3d(pixel.x(), pixel.y(), 1).transformBy(inverse);
            const auto ray = b - a;
            if (std::abs(ray.z) < 1e-14)
                throw std::runtime_error("View ray parallel to XY plane");
            const auto hit = a - ray * (a.z / ray.z);
            return Point3d{hit.x, hit.y, 0};
        });
}

std::vector<Handle> Viewport::select(QPoint from, QPoint to, bool crossing) const
{
    impl_->drawing->check();
    return detail::invokeSdk(
        [&]
        {
            const OdGsDCPoint points[] = {{from.x(), from.y()}, {to.x(), to.y()}};
            PickResult found(impl_->drawing->db->getModelSpaceId());
            impl_->view->select(points, 2, &found, crossing ? OdGsView::kCrossing : OdGsView::kWindow);
            return std::vector<Handle>(found.handles.begin(), found.handles.end());
        });
}
} // namespace pythonoda::oda
