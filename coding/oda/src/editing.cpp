#include "annotations.h"
#include "curve_operations.h"
#include "solids.h"
#include <DbArc.h>
#include <DbBlockReference.h>
#include <DbBlockTableRecord.h>
#include <DbCircle.h>
#include <DbLayerTable.h>
#include <DbLayerTableRecord.h>
#include <DbLine.h>
#include <DbPolyline.h>
#include <Ge/GeScale3d.h>
#include <QSet>
#include <RxDynamicModule.h>
#include <cmath>
#include <type_traits>

namespace pythonoda::oda
{
namespace detail
{
OdString layerName(const std::wstring &name)
{
    if (name.empty() || name.find(L'\0') != std::wstring::npos)
        throw std::invalid_argument("Invalid layer name");
    return OdString(name.c_str());
}

void checkWritable(const OdDbObjectId &id)
{
    OdDbLayerTableRecordPtr layer = id.safeOpenObject();
    if (layer->isLocked() || layer->isDependent())
        throw std::invalid_argument("图层已锁定或属于外部参照，请先解锁或选择其他图层");
    if (layer->isOff() || layer->isFrozen())
        throw std::invalid_argument("图层已隐藏或冻结，请先显示图层");
}

OdDbObjectId targetLayer(OdDbDatabase *db, const std::wstring &name)
{
    OdDbLayerTablePtr layers = db->getLayerTableId().safeOpenObject();
    const auto id = layers->getAt(layerName(name));
    if (id.isNull())
        throw std::invalid_argument("Layer does not exist");
    checkWritable(id);
    return id;
}

OdDbObjectId flagTarget(OdDbDatabase *db, const SetLayerFlag &edit)
{
    OdDbLayerTablePtr layers = db->getLayerTableId().safeOpenObject();
    const auto id = layers->getAt(layerName(edit.name));
    if (id.isNull())
        throw std::invalid_argument("图层不存在");
    OdDbLayerTableRecordPtr layer = id.safeOpenObject();
    if (layer->isDependent())
        throw std::invalid_argument("不能修改外部参照图层");
    if (edit.flag == LayerFlag::Off && layer->isFrozen())
        throw std::invalid_argument("冻结层的显隐状态暂不支持编辑");
    return id;
}

void assignLayer(OdDbEntity *entity, const OdDbObjectId &id)
{
    const auto status = entity->setLayer(id, false);
    if (status != eOk)
        throw OdError(status);
}

OdDbEntityPtr editable(OdDbDatabase *db, Handle handle, OdDb::OpenMode mode, bool boundary)
{
    const auto id = db->getOdDbObjectId(OdDbHandle(handle), false);
    if (id.isNull() || id.isErased())
        throw std::invalid_argument("Missing or erased entity");
    auto entity = OdDbEntity::cast(id.safeOpenObject(mode));
    if (entity.isNull() || entity->ownerId() != db->getModelSpaceId() ||
        (entity->isA() != OdDbLine::desc() && entity->isA() != OdDbCircle::desc() && entity->isA() != OdDbArc::desc() &&
         entity->isA() != OdDbPolyline::desc() && !annotation(entity) && !isSolid(entity)))
        throw std::invalid_argument("请选择支持编辑的模型空间对象");
    if (!boundary)
    {
        checkBlockReference(entity);
        checkWritable(entity->layerId());
    }
    else
    {
        OdDbLayerTableRecordPtr layer = entity->layerId().safeOpenObject();
        if (layer->isOff() || layer->isFrozen() || entity->visibility() != OdDb::kVisible)
            throw std::invalid_argument("作为参考的图元必须可见");
    }
    return entity;
}

void checkPlanarEntity(OdDbEntity *entity, Vector3d delta)
{
    if (!entity)
        throw std::invalid_argument("请选择直线、圆、圆弧或多段线");
    if (!std::isfinite(delta.x) || !std::isfinite(delta.y))
        throw std::invalid_argument("位移必须为有限值");
    if (delta.z != 0)
        throw std::invalid_argument("Only planar translations are supported");
    const auto shifted = [&](OdGePoint3d p) { return Point3d{p.x + delta.x, p.y + delta.y, p.z}; };
    if (auto line = OdDbLine::cast(entity); !line.isNull())
    {
        const auto n = line->normal();
        if (line->thickness() != 0)
            throw std::invalid_argument("Cannot edit a thick line");
        validatePlanar(Line{shifted(line->startPoint()), shifted(line->endPoint()), {n.x, n.y, n.z}});
    }
    else if (auto arc = OdDbArc::cast(entity); !arc.isNull())
    {
        if (arc->thickness() != 0)
            throw std::invalid_argument("不能编辑带厚度的圆弧");
        const auto n = arc->normal();
        validatePlanar(
            Arc{shifted(arc->center()), arc->radius(), arc->startAngle(), positiveAngle(arc->endAngle() - arc->startAngle()), {n.x, n.y, n.z}});
    }
    else if (auto poly = OdDbPolyline::cast(entity); !poly.isNull())
    {
        if (poly->thickness() != 0 || poly->hasWidth() || poly->hasBulges() || poly->elevation() != 0)
            throw std::invalid_argument("只支持零高程、无厚度和宽度的直线段多段线");
        const auto n = poly->normal();
        Polyline path;
        path.normal = {n.x, n.y, n.z};
        path.closed = poly->isClosed();
        for (unsigned i = 0; i < poly->numVerts(); ++i)
        {
            OdGePoint3d p;
            poly->getPointAt(i, p);
            path.points.push_back(shifted(p));
        }
        validatePlanar(path);
    }
    else if (auto circle = OdDbCircle::cast(entity); !circle.isNull())
    {
        const auto n = circle->normal();
        if (circle->thickness() != 0)
            throw std::invalid_argument("Cannot edit a thick circle");
        validatePlanar(Circle{shifted(circle->center()), circle->radius(), {n.x, n.y, n.z}});
    }
    else
    {
        EntityInfo info;
        inspectAnnotation(entity, info);
        if (!info.planar())
            throw std::invalid_argument("仅支持平面文字、尺寸或块参照");
    }
}

void checkTransform(OdDbEntity *entity, Vector3d delta = {})
{
    if (isSolid(entity))
        validateDisplacement(delta);
    else
        checkPlanarEntity(entity, delta);
}

void checkGeometry(OdDbEntity *entity, const SetGeometry &edit)
{
    // 必须先检查原有几何，防止把有高程、厚度或倾斜法向的对象悄悄降维。
    checkPlanarEntity(entity);
    if (entity->isA() != (std::holds_alternative<Line>(edit.geometry) ? OdDbLine::desc() : OdDbCircle::desc()))
        throw std::invalid_argument("不允许改变图元类型");
    std::visit([](const auto &shape) { validatePlanar(shape); }, edit.geometry);
}

detail::Curves prepareCurve(OdDbDatabase *db, const Edit &change)
{
    // 曲线求值和实体求交是独立协议扩展。缺少模块时在写事务开始前报错。
    auto functions = ::odrxDynamicLinker()->loadModule(OdCurveFunctionsModuleName);
    if (functions.isNull())
        throw std::runtime_error("未加载 ODA OdCurveFunctions");
    detail::Curves result;
    if (auto *offset = std::get_if<OffsetEntity>(&change))
    {
        auto source = OdDbCurve::cast(editable(db, offset->handle, OdDb::kForRead));
        checkPlanarEntity(source);
        result = detail::offset(source, *offset);
    }
    else if (auto *trim = std::get_if<TrimEntity>(&change))
    {
        auto source = OdDbCurve::cast(editable(db, trim->handle, OdDb::kForRead));
        checkPlanarEntity(source);
        auto intersections = ::odrxDynamicLinker()->loadModule(OdExEntityIntersectionModuleName);
        if (intersections.isNull())
            throw std::runtime_error("未加载 ODA ExEntityIntersection");
        detail::Curves cutters;
        for (auto id : trim->cutters)
        {
            if (id == trim->handle)
                throw std::invalid_argument("修剪对象不能作为自身边界");
            auto edge = OdDbCurve::cast(editable(db, id, OdDb::kForRead, true));
            checkPlanarEntity(edge);
            cutters.push_back(edge);
        }
        result = detail::trim(source, cutters, trim->pick);
    }
    for (auto &curve : result)
        checkPlanarEntity(curve);
    return result;
}

// startUndoRecord 会立即清空已有的重做栈。先检查整批输入，并允许后续操作引用本批次新建的图层。
void validateBatch(OdDbDatabase *db, const std::vector<Edit> &changes)
{
    OdDbLayerTablePtr layers = db->getLayerTableId().safeOpenObject();
    QSet<QString> pending;
    QSet<Handle> erased;
    for (const auto &change : changes)
    {
        std::visit(
            [&](const auto &op)
            {
                using T = std::decay_t<decltype(op)>;
                if constexpr (std::is_same_v<T, CreateLayer>)
                {
                    const auto key = QString::fromStdWString(op.name).toCaseFolded();
                    if (pending.contains(key) || layers->has(layerName(op.name)))
                        throw std::invalid_argument("Duplicate layer");
                    pending.insert(key);
                }
                else if constexpr (std::is_same_v<T, DefineBlock> || std::is_same_v<T, RenameBlock> || std::is_same_v<T, DeleteBlock> ||
                                   std::is_same_v<T, SetText> || std::is_same_v<T, AddText> || std::is_same_v<T, AddDimension> ||
                                   std::is_same_v<T, InsertBlock>)
                {
                    if constexpr (std::is_same_v<T, AddText> || std::is_same_v<T, AddDimension> || std::is_same_v<T, InsertBlock>)
                        if (!pending.contains(QString::fromStdWString(op.layer).toCaseFolded()))
                            targetLayer(db, op.layer);
                    validateAnnotation(db, op);
                }
                else if constexpr (std::is_same_v<T, AddSolid> || std::is_same_v<T, ExtrudeProfile>)
                {
                    if (!pending.contains(QString::fromStdWString(op.layer).toCaseFolded()))
                        targetLayer(db, op.layer);
                    if constexpr (std::is_same_v<T, AddSolid>)
                        bounds(op.shape);
                    else
                        validateProfile(db, op);
                }
                else if constexpr (std::is_same_v<T, CombineSolids>)
                {
                    if (erased.contains(op.target) || erased.contains(op.tool))
                        throw std::invalid_argument("操作数已移除");
                    // 前序操作可能改变操作数的位置，后续布尔运算要等到执行点再检验体积干涉。
                    if (&change == &changes.front())
                        validateOperands(db, op);
                    erased.insert(op.tool);
                }
                else if constexpr (std::is_same_v<T, SetLayerFlag>)
                    flagTarget(db, op);
                else
                {
                    if constexpr (std::is_same_v<T, AddLine> || std::is_same_v<T, AddCircle> || std::is_same_v<T, AddArc> ||
                                  std::is_same_v<T, AddPolyline> || std::is_same_v<T, ChangeLayer>)
                        if (!pending.contains(QString::fromStdWString(op.layer).toCaseFolded()))
                            targetLayer(db, op.layer);
                    if constexpr (std::is_same_v<T, AddLine>)
                        validatePlanar(op.line);
                    else if constexpr (std::is_same_v<T, AddCircle>)
                        validatePlanar(op.circle);
                    else if constexpr (std::is_same_v<T, AddArc>)
                        validatePlanar(op.arc);
                    else if constexpr (std::is_same_v<T, AddPolyline>)
                        validatePlanar(op.path);
                    else
                    {
                        if (erased.contains(op.handle))
                            throw std::invalid_argument("Entity already erased in batch");
                        auto entity = editable(db, op.handle, OdDb::kForRead);
                        if constexpr (std::is_same_v<T, SetGeometry>)
                            checkGeometry(entity, op);
                        if constexpr (std::is_same_v<T, MoveEntity> || std::is_same_v<T, CopyEntity>)
                            checkTransform(entity, op.delta);
                        if constexpr (std::is_same_v<T, RotateSolid>)
                        {
                            if (!isSolid(entity))
                                throw std::invalid_argument("空间旋转仅支持三维实体");
                            rotationAxis(op.first, op.second, op.degrees);
                        }
                        if constexpr (std::is_same_v<T, MirrorEntity>)
                        {
                            checkPlanarEntity(entity);
                            validatePlanar(Line{op.first, op.second});
                            if (annotation(entity) && entity->isA() != OdDbBlockReference::desc())
                                throw std::invalid_argument("镜像支持平面曲线和块参照");
                        }
                        if constexpr (std::is_same_v<T, RotateEntity> || std::is_same_v<T, CopyEntity>)
                        {
                            checkTransform(entity);
                            if (!std::isfinite(op.base.x) || !std::isfinite(op.base.y) || op.base.z != 0 || !std::isfinite(op.degrees))
                                throw std::invalid_argument("旋转需要平面基点和有限角度");
                        }
                        if constexpr (std::is_same_v<T, EraseEntity>)
                        {
                            checkTransform(entity);
                            erased.insert(op.handle);
                        }
                    }
                }
            },
            change);
    }
}

Handle perform(OdDbDatabase *db, const CreateLayer &edit)
{
    const auto name = layerName(edit.name);
    OdDbLayerTablePtr layers = db->getLayerTableId().safeOpenObject(OdDb::kForWrite);
    if (layers->has(name))
        throw std::invalid_argument("Duplicate layer");
    auto layer = OdDbLayerTableRecord::createObject();
    layer->setName(name);
    layers->add(layer);
    return layer->handle();
}

Handle perform(OdDbDatabase *db, const SetLayerFlag &edit)
{
    // 必须允许对已锁定的图层执行解锁，实体写权限和图层管理权限分开检查。
    const auto id = flagTarget(db, edit);
    OdDbLayerTableRecordPtr layer = id.safeOpenObject(OdDb::kForWrite);
    if (edit.flag == LayerFlag::Locked)
        layer->setIsLocked(edit.value);
    else
        layer->setIsOff(edit.value);
    return layer->handle();
}

Handle append(OdDbDatabase *db, OdDbEntity *entity, const std::wstring &layer)
{
    assignLayer(entity, targetLayer(db, layer));
    OdDbBlockTableRecordPtr model = db->getModelSpaceId().safeOpenObject(OdDb::kForWrite);
    model->appendOdDbEntity(entity);
    return entity->handle();
}

Handle perform(OdDbDatabase *db, const AddLine &edit)
{
    validatePlanar(edit.line);
    auto line = OdDbLine::createObject();
    line->setDatabaseDefaults(db);
    const auto &a = edit.line.start;
    const auto &b = edit.line.end;
    line->setStartPoint(OdGePoint3d(a.x, a.y, a.z));
    line->setEndPoint(OdGePoint3d(b.x, b.y, b.z));
    return append(db, line, edit.layer);
}

Handle perform(OdDbDatabase *db, const AddCircle &edit)
{
    validatePlanar(edit.circle);
    auto circle = OdDbCircle::createObject();
    circle->setDatabaseDefaults(db);
    const auto &center = edit.circle.center;
    circle->setCenter(OdGePoint3d(center.x, center.y, center.z));
    circle->setNormal(OdGeVector3d::kZAxis);
    circle->setRadius(edit.circle.radius);
    return append(db, circle, edit.layer);
}

Handle perform(OdDbDatabase *db, const AddArc &edit)
{
    const auto &a = edit.arc;
    auto arc = OdDbArc::createObject();
    arc->setDatabaseDefaults(db);
    arc->setNormal(OdGeVector3d::kZAxis);
    arc->setCenter(OdGePoint3d(a.center.x, a.center.y, 0));
    arc->setRadius(a.radius);
    arc->setStartAngle(positiveAngle(a.start));
    arc->setEndAngle(positiveAngle(a.start + a.sweep));
    return append(db, arc, edit.layer);
}

Handle perform(OdDbDatabase *db, const AddPolyline &edit)
{
    // 矩形和折线写入真正的 LWPOLYLINE，闭合只设标志位，末端不重复首点。
    auto poly = OdDbPolyline::createObject();
    poly->setDatabaseDefaults(db);
    poly->setNormal(OdGeVector3d::kZAxis);
    poly->setElevation(0);
    for (const auto &p : edit.path.points)
        poly->addVertexAt(poly->numVerts(), OdGePoint2d(p.x, p.y));
    poly->setClosed(edit.path.closed);
    return append(db, poly, edit.layer);
}

Handle perform(OdDbDatabase *db, const ChangeLayer &edit)
{
    auto entity = editable(db, edit.handle, OdDb::kForWrite);
    // 改层只写属性，不通过投影重建几何，原始 Z 值、法向及厚度都应保留。
    assignLayer(entity, targetLayer(db, edit.layer));
    return edit.handle;
}

Handle perform(OdDbDatabase *db, const SetGeometry &edit)
{
    auto entity = editable(db, edit.handle, OdDb::kForWrite);
    checkGeometry(entity, edit);
    const auto point = [](Point3d p) { return OdGePoint3d(p.x, p.y, p.z); };
    // 原位写入，只改指定几何，保留句柄、图层和附加信息。
    if (auto *shape = std::get_if<Line>(&edit.geometry))
    {
        auto line = OdDbLine::cast(entity);
        line->setStartPoint(point(shape->start));
        line->setEndPoint(point(shape->end));
    }
    else
    {
        auto circle = OdDbCircle::cast(entity);
        const auto &value = std::get<Circle>(edit.geometry);
        circle->setCenter(point(value.center));
        circle->setRadius(value.radius);
    }
    return edit.handle;
}

Handle perform(OdDbDatabase *db, const MoveEntity &edit)
{
    auto entity = editable(db, edit.handle, OdDb::kForWrite);
    checkTransform(entity, edit.delta);
    const auto status = entity->transformBy(OdGeMatrix3d::translation(OdGeVector3d(edit.delta.x, edit.delta.y, edit.delta.z)));
    if (status != eOk)
        throw OdError(status);
    return edit.handle;
}

Handle perform(OdDbDatabase *db, const CopyEntity &edit)
{
    auto source = editable(db, edit.handle, OdDb::kForRead);
    checkTransform(source, edit.delta);
    OdDbEntityPtr copy;
    auto transform = OdGeMatrix3d::translation(OdGeVector3d(edit.delta.x, edit.delta.y, edit.delta.z));
    if (edit.degrees != 0)
        transform = transform * OdGeMatrix3d::rotation(std::remainder(edit.degrees, 360.0) * pi / 180, OdGeVector3d::kZAxis,
                                                       OdGePoint3d(edit.base.x, edit.base.y, 0));
    const auto status = source->getTransformedCopy(transform, copy);
    if (status != eOk)
        throw OdError(status);
    if (copy.isNull())
        throw std::runtime_error("复制未生成实体");
    return append(db, copy, static_cast<const wchar_t *>(source->layer()));
}

Handle perform(OdDbDatabase *db, const MirrorEntity &edit)
{
    auto src = editable(db, edit.handle, OdDb::kForRead);
    OdDbEntityPtr copy;
    auto status = src->getTransformedCopy(OdGeMatrix3d::kIdentity, copy);
    if (status != eOk)
        throw OdError(status);
    if (copy.isNull())
        throw std::runtime_error("镜像复制失败");
    // 保留线型、颜色等原图属性。始终在正 Z 平面写入，反射会反转圆弧的起止顺序。
    const auto angle = 2 * std::atan2(edit.second.y - edit.first.y, edit.second.x - edit.first.x);
    const auto c = std::cos(angle), s = std::sin(angle);
    auto reflect = [&](OdGePoint3d p)
    {
        const auto x = p.x - edit.first.x, y = p.y - edit.first.y;
        return OdGePoint3d(edit.first.x + c * x + s * y, edit.first.y + s * x - c * y, 0);
    };
    if (auto l = OdDbLine::cast(copy); !l.isNull())
    {
        l->setStartPoint(reflect(l->startPoint()));
        l->setEndPoint(reflect(l->endPoint()));
    }
    else if (auto circle = OdDbCircle::cast(copy); !circle.isNull())
        circle->setCenter(reflect(circle->center()));
    else if (auto arc = OdDbArc::cast(copy); !arc.isNull())
    {
        const auto start = arc->startAngle(), end = arc->endAngle();
        arc->setCenter(reflect(arc->center()));
        arc->setStartAngle(positiveAngle(angle - end));
        arc->setEndAngle(positiveAngle(angle - start));
    }
    else if (auto path = OdDbPolyline::cast(copy); !path.isNull())
    {
        for (unsigned i = 0; i < path->numVerts(); ++i)
        {
            OdGePoint3d p;
            path->getPointAt(i, p);
            p = reflect(p);
            path->setPointAt(i, OdGePoint2d(p.x, p.y));
        }
    }
    else if (auto b = OdDbBlockReference::cast(copy); !b.isNull())
    {
        auto k = b->scaleFactors();
        const auto r = b->rotation();
        b->setPosition(reflect(b->position()));
        k.sy = -k.sy;
        b->setScaleFactors(k);
        b->setRotation(positiveAngle(angle - r));
    }
    else
        throw std::invalid_argument("对象不支持镜像");
    checkPlanarEntity(copy);
    return append(db, copy, static_cast<const wchar_t *>(src->layer()));
}

Handle perform(OdDbDatabase *db, const RotateEntity &edit)
{
    auto entity = editable(db, edit.handle, OdDb::kForWrite);
    checkTransform(entity);
    const auto matrix =
        OdGeMatrix3d::rotation(std::remainder(edit.degrees, 360.0) * pi / 180, OdGeVector3d::kZAxis, OdGePoint3d(edit.base.x, edit.base.y, 0));
    const auto status = entity->transformBy(matrix);
    if (status != eOk)
        throw OdError(status);
    checkTransform(entity);
    return edit.handle;
}

Handle perform(OdDbDatabase *db, const EraseEntity &edit)
{
    auto entity = editable(db, edit.handle, OdDb::kForWrite);
    checkTransform(entity);
    const auto status = entity->erase();
    if (status != eOk)
        throw OdError(status);
    return edit.handle;
}
} // namespace detail

using namespace detail;

bool Drawing::interferes(Handle first, Handle second) const
{
    impl_->check();
    return detail::invokeSdk([&] { return detail::interferes(impl_->db, first, second); });
}

std::vector<EntityInfo> Drawing::previewCurve(const Edit &change) const
{
    impl_->check();
    if (!std::holds_alternative<OffsetEntity>(change) && !std::holds_alternative<TrimEntity>(change))
        throw std::invalid_argument("预览只接受偏移或修剪");
    return detail::invokeSdk(
        [&]
        {
            auto curves = prepareCurve(impl_->db, change);
            std::vector<EntityInfo> result(curves.size());
            for (std::size_t i = 0; i < curves.size(); ++i)
                detail::readGeometry(curves[i], result[i]);
            return result;
        });
}

bool Drawing::atomic(const std::function<void()> &body)
{
    impl_->check();
    if (impl_->grouping)
        throw std::logic_error("Only one command may own the transaction");
    auto &state = *impl_;
    state.grouping = true;
    state.pending = false;
    state.rejected = false;
    try
    {
        body();
        if (state.rejected)
            throw std::runtime_error("An earlier write in this command failed");
        if (state.pending)
            detail::invokeSdk([&] { state.db->endTransaction(); });
        state.grouping = false;
        return state.pending;
    }
    catch (...)
    {
        state.grouping = false;
        if (state.pending)
        {
            try
            {
                detail::invokeSdk(
                    [&]
                    {
                        state.db->abortTransaction();
                        // 27.10 会保留中止事务的空记录，将它从历史中移除。
                        if (state.db->hasUndo())
                        {
                            state.db->undo();
                            state.db->clearRedo();
                        }
                    });
            }
            catch (...)
            {
                state.recoveryRequired = true;
                throw;
            }
        }
        throw;
    }
}

std::vector<Handle> Drawing::apply(const std::vector<Edit> &changes)
{
    impl_->check();
    std::vector<Handle> result;
    if (changes.empty())
        return result;
    auto write = [&]
    {
        if (impl_->rejected)
            throw std::logic_error("Command already rejected");
        try
        {
            detail::invokeSdk(
                [&]
                {
                    result.reserve(changes.size());
                    auto &db = impl_->db;
                    validateBatch(db, changes);
                    // 偏移与修剪可能产生多段。一次只处理一条源曲线，以免预计算使用已被同批编辑改变的几何。
                    detail::Curves curves;
                    for (const auto &change : changes)
                        if (std::holds_alternative<OffsetEntity>(change) || std::holds_alternative<TrimEntity>(change))
                        {
                            if (changes.size() != 1)
                                throw std::invalid_argument("偏移或修剪每次只处理一条源曲线");
                            curves = prepareCurve(db, change);
                        }
                    // 同一条宿主命令内多次调用 API，只有第一次有效写入会开启撤销组。
                    if (!impl_->pending)
                    {
                        db->startUndoRecord();
                        db->startTransaction();
                        impl_->pending = true;
                    }
                    for (const auto &change : changes)
                        std::visit(
                            [&](const auto &op)
                            {
                                using T = std::decay_t<decltype(op)>;
                                if constexpr (std::is_same_v<T, OffsetEntity> || std::is_same_v<T, TrimEntity>)
                                {
                                    auto source = editable(db, op.handle, OdDb::kForWrite);
                                    const std::wstring layer = static_cast<const wchar_t *>(source->layer());
                                    auto it = curves.begin();
                                    if constexpr (std::is_same_v<T, TrimEntity>)
                                    {
                                        // 将原句柄、扩展字典和 XData 交给首个保留段。
                                        source->handOverTo(*it++);
                                        result.push_back(op.handle);
                                    }
                                    for (; it != curves.end(); ++it)
                                        result.push_back(append(db, *it, layer));
                                    curves.clear();
                                }
                                else
                                {
                                    if constexpr (std::is_same_v<T, CombineSolids>)
                                        if (&change != &changes.front())
                                            validateOperands(db, op);
                                    result.push_back(perform(db, op));
                                }
                            },
                            change);
                });
        }
        catch (...)
        {
            impl_->rejected = true;
            throw;
        }
    };
    if (impl_->grouping)
        write();
    else
        atomic(write);
    return result;
}

bool Drawing::undo()
{
    impl_->check();
    if (impl_->grouping)
        throw std::logic_error("Cannot change history during a command");
    return detail::invokeSdk(
        [&]
        {
            if (!impl_->db->hasUndo())
                return false;
            impl_->db->undo();
            return true;
        });
}

bool Drawing::redo()
{
    impl_->check();
    if (impl_->grouping)
        throw std::logic_error("Cannot change history during a command");
    return detail::invokeSdk(
        [&]
        {
            if (!impl_->db->hasRedo())
                return false;
            impl_->db->redo();
            return true;
        });
}
} // namespace pythonoda::oda
