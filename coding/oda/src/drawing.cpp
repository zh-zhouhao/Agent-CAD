#include "drawing_impl.h"

#include <DbBlockTableRecord.h>
#include <DbCircle.h>
#include <DbLayerTable.h>
#include <DbLayerTableRecord.h>
#include <DbLine.h>
#include <DbObjectIterator.h>
#include <QDir>
#include <pythonoda/storage/publish_copy.h>

namespace pythonoda::oda
{
namespace
{
OdString nativePath(const QString &path)
{
    return OdString(QDir::toNativeSeparators(path).toStdWString().c_str());
}

OdDbDatabasePtr readDatabase(detail::RuntimeState &runtime, const QString &path)
{
    // 完整读取，配合 DrawingSource 持有的共享只读句柄。模型和图层都从同一个数据库取得。
    auto db = runtime.services.readFile(nativePath(path), false, false, Oda::kShareDenyNo);
    if (db.isNull())
        throw std::runtime_error("Drawings returned an empty database");
    return db;
}

Point3d point(const OdGePoint3d &p)
{
    return {p.x, p.y, p.z};
}

Vector3d vector(const OdGeVector3d &v)
{
    return {v.x, v.y, v.z};
}

ModelSnapshot inspect(OdDbDatabase *db)
{
    ModelSnapshot result;
    result.insertionUnits = static_cast<int>(db->getINSUNITS());
    OdDbLayerTableRecordPtr current = db->getCLAYER().safeOpenObject();
    result.currentLayer = static_cast<const wchar_t *>(current->getName());
    OdDbLayerTablePtr layers = db->getLayerTableId().safeOpenObject();
    for (auto it = layers->newIterator(); !it->done(); it->step())
    {
        OdDbLayerTableRecordPtr layer = it->getRecordId().safeOpenObject();
        result.layers.emplace(static_cast<const wchar_t *>(layer->getName()), LayerInfo{layer->isLocked(), layer->isOff(), layer->isFrozen()});
    }
    OdDbBlockTableRecordPtr model = db->getModelSpaceId().safeOpenObject();
    for (auto it = model->newIterator(); !it->done(); it->step())
    {
        const auto entity = it->entity();
        if (entity.isNull())
            throw std::runtime_error("Unreadable model space entity");
        EntityInfo info;
        info.type = static_cast<const wchar_t *>(entity->isA()->name());
        info.layer = static_cast<const wchar_t *>(entity->layer());
        if (auto line = OdDbLine::cast(entity); !line.isNull())
        {
            info.geometry = Line{point(line->startPoint()), point(line->endPoint()), vector(line->normal())};
            info.thickness = line->thickness();
        }
        else if (auto circle = OdDbCircle::cast(entity); !circle.isNull())
        {
            info.geometry = Circle{point(circle->center()), circle->radius(), vector(circle->normal())};
            info.thickness = circle->thickness();
        }
        if (!result.entities.emplace(static_cast<Handle>(entity->handle()), std::move(info)).second)
            throw std::runtime_error("Duplicate model space handle");
    }
    return result;
}

void beginHistory(OdDbDatabase *db)
{
    db->disableUndoRecording(false);
    db->clearUndo();
}
} // namespace

Drawing::Drawing(std::unique_ptr<Impl> impl) : impl_(std::move(impl))
{
}

Drawing::~Drawing() = default;

std::unique_ptr<Drawing> Drawing::create(Runtime &runtime)
{
    runtime.state_->checkThread();
    return detail::invokeSdk(
        [&]
        {
            auto state = std::make_unique<Impl>();
            state->runtime = runtime.state_;
            state->db = state->runtime->services.createDatabase(true, OdDb::kMetric);
            if (state->db.isNull())
                throw std::runtime_error("Cannot create a drawing");
            state->db->setINSUNITS(OdDb::kUnitsMillimeters);
            beginHistory(state->db);
            return std::unique_ptr<Drawing>(new Drawing(std::move(state)));
        });
}

std::unique_ptr<Drawing> Drawing::open(Runtime &runtime, const std::filesystem::path &path)
{
    runtime.state_->checkThread();
    auto input = storage::DrawingSource::open(QString::fromStdWString(path.native()));
    if (const auto *error = std::get_if<storage::SourceFailure>(&input))
        throw std::runtime_error("DWG source unavailable, category " + std::to_string(static_cast<int>(error->code)) + ", OS " +
                                 std::to_string(error->nativeError));
    return detail::invokeSdk(
        [&]
        {
            auto state = std::make_unique<Impl>();
            state->runtime = runtime.state_;
            state->source = std::move(std::get<0>(input));
            state->db = readDatabase(*state->runtime, state->source->path());
            state->version = state->db->originalFileVersion();
            beginHistory(state->db);
            return std::unique_ptr<Drawing>(new Drawing(std::move(state)));
        });
}

ModelSnapshot Drawing::snapshot() const
{
    impl_->check();
    return detail::invokeSdk([&] { return inspect(impl_->db); });
}

void Drawing::saveCopy(const std::filesystem::path &path) const
{
    impl_->check();
    if (impl_->grouping)
        throw std::logic_error("Cannot export a command in progress");
    const auto expected = snapshot();
    detail::invokeSdk(
        [&]
        {
            storage::publishNewDrawing(
                QString::fromStdWString(path.native()),
                [&](const QString &temp) { impl_->db->writeFile(nativePath(temp), OdDb::kDwg, impl_->version); },
                [&](const QString &temp)
                {
                    // 单独解析暂存文件，不能从活动数据库读取来“验证”刚写入的结果。
                    auto reopened = readDatabase(*impl_->runtime, temp);
                    if (reopened->originalFileVersion() != impl_->version)
                        throw std::runtime_error("DWG version mismatch");
                    const auto difference = firstDifference(expected, inspect(reopened));
                    if (!difference.empty())
                        throw std::runtime_error(difference);
                });
        });
}
} // namespace pythonoda::oda
