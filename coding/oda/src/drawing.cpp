#include "annotations.h"
#include "curve_operations.h"
#include "solids.h"

#include <DbArc.h>
#include <DbBlockTableRecord.h>
#include <DbCircle.h>
#include <DbLayerTable.h>
#include <DbLayerTableRecord.h>
#include <DbLine.h>
#include <DbObjectIterator.h>
#include <DbPolyline.h>
#include <QDir>
#include <QFileInfo>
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
    detail::inspectBlocks(db, result);
    OdDbBlockTableRecordPtr model = db->getModelSpaceId().safeOpenObject();
    for (auto it = model->newIterator(); !it->done(); it->step())
    {
        const auto entity = it->entity();
        if (entity.isNull())
            throw std::runtime_error("Unreadable model space entity");
        EntityInfo info;
        info.visible = entity->visibility() == OdDb::kVisible;
        info.type = static_cast<const wchar_t *>(entity->isA()->name());
        info.layer = static_cast<const wchar_t *>(entity->layer());
        detail::readGeometry(entity, info);
        // 仅统计当前模型的直接参照。ODA 的强制引用重建可能要求写权限，快照必须只读。
        if (auto *ref = std::get_if<BlockInstance>(&info.geometry))
        {
            auto b = result.blocks.find(ref->name);
            if (b != result.blocks.end())
                ++b->second.references;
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

// 同一套坐标转换同时服务 DWG 快照与未入库的曲线预览。后者还没有图层记录或句柄。
void detail::readGeometry(const OdDbEntity *entity, EntityInfo &info)
{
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
    else if (auto arc = OdDbArc::cast(entity); !arc.isNull())
    {
        info.geometry = Arc{point(arc->center()), arc->radius(), positiveAngle(arc->startAngle()), positiveAngle(arc->endAngle() - arc->startAngle()),
                            vector(arc->normal())};
        info.thickness = arc->thickness();
    }
    else if (auto poly = OdDbPolyline::cast(entity); !poly.isNull())
    {
        Polyline path;
        path.closed = poly->isClosed();
        path.normal = vector(poly->normal());
        for (unsigned i = 0; i < poly->numVerts(); ++i)
        {
            OdGePoint3d p;
            poly->getPointAt(i, p);
            path.points.push_back(point(p));
            if (poly->hasBulges())
                path.bulges.push_back(poly->getBulgeAt(i));
            if (poly->hasWidth())
            {
                double start = 0, end = 0;
                poly->getWidthsAt(i, start, end);
                path.widths.insert(path.widths.end(), {start, end});
            }
        }
        info.geometry = std::move(path);
        info.thickness = poly->thickness();
    }
    else if (!detail::inspectSolid(entity, info))
        detail::inspectAnnotation(entity, info);
}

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

std::unique_ptr<Drawing> Drawing::recover(Runtime &runtime, const std::filesystem::path &snapshot)
{
    auto recovered = open(runtime, snapshot);
    // 已完整读入内存。恢复图没有工作路径，绝不能用 Ctrl+S 写回原件或恢复目录。
    recovered->impl_->source.reset();
    return recovered;
}

ModelSnapshot Drawing::snapshot() const
{
    impl_->check();
    return detail::invokeSdk([&] { return inspect(impl_->db); });
}

std::filesystem::path Drawing::path() const
{
    return (impl_->source ? impl_->source->path() : impl_->workingPath).toStdWString();
}

bool Drawing::hasWorkingFile() const
{
    return !impl_->workingPath.isEmpty();
}

void Drawing::saveAs(const std::filesystem::path &path)
{
    publish(path, Output::SaveAs);
}

std::filesystem::path Drawing::save()
{
    if (!hasWorkingFile())
        throw std::logic_error("请先另存为新的工作图");
    return publish(path(), Output::Save);
}

void Drawing::saveCopy(const std::filesystem::path &path) const
{
    publish(path, Output::Copy);
}

std::filesystem::path Drawing::publish(const std::filesystem::path &path, Output mode) const
{
    impl_->check();
    if (impl_->grouping)
        throw std::logic_error("Cannot export a command in progress");
    const auto expected = snapshot();
    const auto destination = QFileInfo(QString::fromStdWString(path.native())).absoluteFilePath();
    return detail::invokeSdk(
        [&]() -> std::filesystem::path
        {
            auto write = [&](const QString &temp) { impl_->db->writeFile(nativePath(temp), OdDb::kDwg, impl_->version); };
            auto verify = [&](const QString &temp)
            {
                // 单独解析暂存文件，不能从活动数据库读取来“验证”刚写入的结果。
                auto reopened = readDatabase(*impl_->runtime, temp);
                if (reopened->originalFileVersion() != impl_->version)
                    throw std::runtime_error("DWG version mismatch");
                const auto difference = firstDifference(expected, inspect(reopened));
                if (!difference.empty())
                    throw std::runtime_error(difference);
            };
            if (mode == Output::Copy)
            {
                storage::publishNewDrawing(destination, write, verify);
                return {};
            }
            auto published = storage::publishWorkingDrawing(destination, write, verify, mode == Output::Save ? &impl_->baseline : nullptr);
            // 成功后再切换基线。继续使用同一数据库，避免丢掉视口、选择和撤销历史。
            impl_->workingPath = destination;
            impl_->baseline = std::move(published.baseline);
            impl_->source.reset();
            return published.backup.toStdWString();
        });
}
} // namespace pythonoda::oda
