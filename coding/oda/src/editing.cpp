#include "drawing_impl.h"
#include <DbBlockTableRecord.h>
#include <DbCircle.h>
#include <DbLayerTable.h>
#include <DbLayerTableRecord.h>
#include <DbLine.h>
#include <QSet>
#include <type_traits>

namespace pythonoda::oda
{
namespace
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
        throw std::invalid_argument("Layer locked or externally dependent");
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

void assignLayer(OdDbEntity *entity, const OdDbObjectId &id)
{
    const auto status = entity->setLayer(id, false);
    if (status != eOk)
        throw OdError(status);
}

OdDbEntityPtr editable(OdDbDatabase *db, Handle handle, OdDb::OpenMode mode)
{
    const auto id = db->getOdDbObjectId(OdDbHandle(handle), false);
    if (id.isNull() || id.isErased())
        throw std::invalid_argument("Missing or erased entity");
    auto entity = OdDbEntity::cast(id.safeOpenObject(mode));
    if (entity.isNull() || entity->ownerId() != db->getModelSpaceId() || (entity->isA() != OdDbLine::desc() && entity->isA() != OdDbCircle::desc()))
        throw std::invalid_argument("Expected a direct model space line or circle");
    checkWritable(entity->layerId());
    return entity;
}

void checkPlanarEntity(OdDbEntity *entity, Vector3d delta = {})
{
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
    else
    {
        auto circle = OdDbCircle::cast(entity);
        const auto n = circle->normal();
        if (circle->thickness() != 0)
            throw std::invalid_argument("Cannot edit a thick circle");
        validatePlanar(Circle{shifted(circle->center()), circle->radius(), {n.x, n.y, n.z}});
    }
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
                else
                {
                    if constexpr (std::is_same_v<T, AddLine> || std::is_same_v<T, AddCircle> || std::is_same_v<T, ChangeLayer>)
                        if (!pending.contains(QString::fromStdWString(op.layer).toCaseFolded()))
                            targetLayer(db, op.layer);
                    if constexpr (std::is_same_v<T, AddLine>)
                        validatePlanar(op.line);
                    else if constexpr (std::is_same_v<T, AddCircle>)
                        validatePlanar(op.circle);
                    else
                    {
                        if (erased.contains(op.handle))
                            throw std::invalid_argument("Entity already erased in batch");
                        auto entity = editable(db, op.handle, OdDb::kForRead);
                        if constexpr (std::is_same_v<T, MoveEntity>)
                            checkPlanarEntity(entity, op.delta);
                        if constexpr (std::is_same_v<T, EraseEntity>)
                        {
                            checkPlanarEntity(entity);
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

Handle perform(OdDbDatabase *db, const ChangeLayer &edit)
{
    auto entity = editable(db, edit.handle, OdDb::kForWrite);
    // 改层只写属性，不通过投影重建几何，原始 Z 值、法向及厚度都应保留。
    assignLayer(entity, targetLayer(db, edit.layer));
    return edit.handle;
}

Handle perform(OdDbDatabase *db, const MoveEntity &edit)
{
    auto entity = editable(db, edit.handle, OdDb::kForWrite);
    checkPlanarEntity(entity, edit.delta);
    const auto status = entity->transformBy(OdGeMatrix3d::translation(OdGeVector3d(edit.delta.x, edit.delta.y, 0)));
    if (status != eOk)
        throw OdError(status);
    return edit.handle;
}

Handle perform(OdDbDatabase *db, const EraseEntity &edit)
{
    auto entity = editable(db, edit.handle, OdDb::kForWrite);
    checkPlanarEntity(entity);
    const auto status = entity->erase();
    if (status != eOk)
        throw OdError(status);
    return edit.handle;
}
} // namespace

std::vector<Handle> Drawing::apply(const std::vector<Edit> &changes)
{
    impl_->check();
    return detail::invokeSdk(
        [&]
        {
            std::vector<Handle> result;
            if (changes.empty())
                return result;
            result.reserve(changes.size());
            auto &db = impl_->db;
            validateBatch(db, changes);
            db->startUndoRecord();
            db->startTransaction();
            try
            {
                for (const auto &change : changes)
                    result.push_back(std::visit([&](const auto &op) { return perform(db, op); }, change));
                db->endTransaction();
            }
            catch (...)
            {
                // 回滚失败时不再把此文档当作可安全保存的活动数据库。
                try
                {
                    db->abortTransaction();
                    // 27.10 会保留中止事务的空撤销记录。将它移出历史，下一次撤销才能命中上一笔有效编辑。
                    if (db->hasUndo())
                    {
                        db->undo();
                        db->clearRedo();
                    }
                }
                catch (...)
                {
                    impl_->recoveryRequired = true;
                    throw;
                }
                throw;
            }
            return result;
        });
}

bool Drawing::undo()
{
    impl_->check();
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
