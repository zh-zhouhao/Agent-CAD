#include "annotations.h"
#include <DbAlignedDimension.h>
#include <DbBlockReference.h>
#include <DbBlockTable.h>
#include <DbBlockTableRecord.h>
#include <DbDiametricDimension.h>
#include <DbDynBlockReference.h>
#include <DbLayerTable.h>
#include <DbLayerTableRecord.h>
#include <DbRadialDimension.h>
#include <DbRotatedDimension.h>
#include <DbText.h>
#include <DbTextStyleTable.h>
#include <DbTextStyleTableRecord.h>
#include <RxDynamicModule.h>
#include <cmath>
#include <set>

namespace pythonoda::oda::detail
{
namespace
{
Point3d value(const OdGePoint3d &p)
{
    return {p.x, p.y, p.z};
}

Vector3d direction(const OdGeVector3d &p)
{
    return {p.x, p.y, p.z};
}

OdGePoint3d point(Point3d p)
{
    return {p.x, p.y, p.z};
}

void planar(Point3d p)
{
    if (!std::isfinite(p.x) || !std::isfinite(p.y) || p.z != 0)
        throw std::invalid_argument("请指定有效的平面坐标");
}

void checkText(const std::wstring &content, double height, double angle)
{
    if (content.size() > 255 || QString::fromStdWString(content).trimmed().isEmpty() || content.find_first_of(L"\r\n") != std::wstring::npos ||
        content.find(L'\0') != std::wstring::npos)
        throw std::invalid_argument("请输入 1 到 255 个字符的单行文字");
    if (!std::isfinite(height) || height <= distanceTolerance || !std::isfinite(angle))
        throw std::invalid_argument("请输入正的字高和有效角度");
}

OdDbObjectId textStyle(OdDbDatabase *db)
{
    // 使用独立样式，不能改动来图的 Standard 或修改已有文字的外观。
    OdDbTextStyleTablePtr table = db->getTextStyleTableId().safeOpenObject();
    const OdString name(L"PythonOda-CJK");
    if (table->has(name))
        return table->getAt(name);
    table->upgradeOpen();
    auto style = OdDbTextStyleTableRecord::createObject();
    style->setName(name);
    table->add(style);
    style->setFileName(L"msyh.ttc");
    style->setFont(L"Microsoft YaHei", false, false, 134, 0);
    return style->objectId();
}

bool localBlock(const OdDbBlockTableRecord *b)
{
    return !b->isLayout() && !b->isAnonymous() && !b->isFromExternalReference() && !b->isFromOverlayReference() && !b->isDependent() &&
           !OdDbDynBlockTableRecord::isDynamicBlock(b);
}

OdDbObjectId block(OdDbDatabase *db, const std::wstring &name)
{
    OdDbBlockTablePtr table = db->getBlockTableId().safeOpenObject();
    auto id = table->getAt(name.c_str());
    if (id.isNull() || id.isErased() || name.find(L'\0') != std::wstring::npos)
        throw std::invalid_argument("找不到指定的块定义");
    OdDbBlockTableRecordPtr record = id.safeOpenObject();
    if (!localBlock(record))
        throw std::invalid_argument("仅支持本地命名块");
    return id;
}

void newName(OdDbDatabase *db, const std::wstring &name)
{
    const auto q = QString::fromStdWString(name);
    if (name.empty() || name.size() > 255 || q.trimmed() != q || name.find_first_of(L"<>/\\\":;?*|,=\x60") != std::wstring::npos ||
        std::any_of(name.begin(), name.end(), [](wchar_t ch) { return ch < 32; }))
        throw std::invalid_argument("块名为空、过长或含有非法字符");
    OdDbBlockTablePtr table = db->getBlockTableId().safeOpenObject();
    if (table->has(name.c_str()))
        throw std::invalid_argument("已有同名块定义");
}

template <typename T> void linear(const T &d, Dimension &v)
{
    v.first = value(d->xLine1Point());
    v.second = value(d->xLine2Point());
    v.location = value(d->dimLinePoint());
    v.normal = direction(d->normal());
}
} // namespace

bool annotation(const OdDbEntity *e)
{
    auto t = e->isA();
    return t == OdDbText::desc() || t == OdDbAlignedDimension::desc() || t == OdDbRotatedDimension::desc() || t == OdDbRadialDimension::desc() ||
           t == OdDbDiametricDimension::desc() || t == OdDbBlockReference::desc();
}

void checkBlockReference(const OdDbEntity *e)
{
    if (e->isA() != OdDbBlockReference::desc())
        return;
    auto ref = OdDbBlockReference::cast(e);
    OdDbBlockTableRecordPtr record = ref->blockTableRecord().safeOpenObject();
    // 只读视图保留复杂参照。简单复制不会重建属性序列、外部链接和动态块实例状态。
    if (!localBlock(record) || record->hasAttributeDefinitions() || !ref->attributeIterator()->done())
        throw std::invalid_argument("仅能编辑不含属性的本地静态块参照");
}

void inspectAnnotation(const OdDbEntity *e, EntityInfo &info)
{
    if (!annotation(e))
        return;
    Dimension v;
    if (auto t = OdDbText::cast(e); !t.isNull())
    {
        info.geometry =
            TextLabel{value(t->position()), static_cast<const wchar_t *>(t->textString()), t->height(), t->rotation(), direction(t->normal())};
        info.thickness = t->thickness();
        return;
    }
    else if (auto b = OdDbBlockReference::cast(e); !b.isNull())
    {
        if (b->blockTableRecord().isNull())
            return;
        OdDbBlockTableRecordPtr record = b->blockTableRecord().safeOpenObject();
        auto k = b->scaleFactors();
        info.geometry = BlockInstance{
            static_cast<const wchar_t *>(record->getName()), value(b->position()), {k.sx, k.sy, k.sz}, b->rotation(), direction(b->normal())};
        return;
    }
    else if (auto d = OdDbRotatedDimension::cast(e); !d.isNull())
    {
        v.kind = DimensionKind::Linear;
        linear(d, v);
        v.rotation = d->rotation();
    }
    else if (auto aligned = OdDbAlignedDimension::cast(e); !aligned.isNull())
        linear(aligned, v);
    else if (auto radial = OdDbRadialDimension::cast(e); !radial.isNull())
    {
        v.kind = DimensionKind::Radius;
        v.first = value(radial->center());
        v.second = value(radial->chordPoint());
        v.leader = radial->leaderLength();
        v.normal = direction(radial->normal());
    }
    else if (auto diametric = OdDbDiametricDimension::cast(e); !diametric.isNull())
    {
        v.kind = DimensionKind::Diameter;
        v.first = value(diametric->chordPoint() + (diametric->farChordPoint() - diametric->chordPoint()) * 0.5);
        v.second = value(diametric->chordPoint());
        v.leader = diametric->leaderLength();
        v.normal = direction(diametric->normal());
    }
    else
        return;
    info.geometry = v;
}

void inspectBlocks(OdDbDatabase *db, ModelSnapshot &model)
{
    OdDbBlockTablePtr table = db->getBlockTableId().safeOpenObject();
    for (auto it = table->newIterator(); !it->done(); it->step())
    {
        OdDbBlockTableRecordPtr b = it->getRecordId().safeOpenObject();
        if (!localBlock(b))
            continue;

        model.blocks.emplace(static_cast<const wchar_t *>(b->getName()),
                             BlockInfo{static_cast<Handle>(b->handle()), value(b->origin()), 0, b->hasAttributeDefinitions()});
    }
}

void validateAnnotation(OdDbDatabase *, const AddText &op)
{
    if (op.text.normal.x != 0 || op.text.normal.y != 0 || op.text.normal.z != 1)
        throw std::invalid_argument("单行文字需要正 Z 法向");
    planar(op.text.position);
    checkText(op.text.content, op.text.height, op.text.rotation);
}

void validateAnnotation(OdDbDatabase *db, const SetText &op)
{
    auto e = editable(db, op.handle, OdDb::kForRead);
    checkPlanarEntity(e);
    if (e->isA() != OdDbText::desc())
        throw std::invalid_argument("请选中一条单行文字");
    checkText(op.content, op.height, op.rotation);
}

void validateAnnotation(OdDbDatabase *, const AddDimension &op)
{
    const auto &v = op.dimension;
    if (v.normal.x != 0 || v.normal.y != 0 || v.normal.z != 1)
        throw std::invalid_argument("尺寸标注需要正 Z 法向");
    planar(v.first);
    planar(v.second);
    planar(v.location);
    if (!std::isfinite(v.rotation) || !std::isfinite(v.measurement()) || v.measurement() <= distanceTolerance || !std::isfinite(v.leader) ||
        v.leader < 0)
        throw std::invalid_argument("标注长度必须大于零，引线长度不能为负");
    if (::odrxDynamicLinker()->loadModule(OdRecomputeDimBlockModuleName).isNull())
        throw std::runtime_error("缺少 ODA RecomputeDimBlock 模块");
}

void validateAnnotation(OdDbDatabase *db, const DefineBlock &op)
{
    newName(db, op.name);
    planar(op.base);
    if (op.members.empty() || std::set<Handle>(op.members.begin(), op.members.end()).size() != op.members.size())
        throw std::invalid_argument("请选取不重复的块成员");
    for (auto id : op.members)
    {
        auto e = editable(db, id, OdDb::kForRead);
        checkPlanarEntity(e);
        if (annotation(e) && e->isA() != OdDbText::desc())
            throw std::invalid_argument("请用曲线与单行文字定义块");
    }
}

void validateAnnotation(OdDbDatabase *db, const InsertBlock &op)
{
    planar(op.position);
    if (!std::isfinite(op.scale) || op.scale <= distanceTolerance || !std::isfinite(op.rotation))
        throw std::invalid_argument("请输入正的缩放比例和有效角度");
    OdDbBlockTableRecordPtr b = block(db, op.name).safeOpenObject();
    if (b->hasAttributeDefinitions())
        throw std::invalid_argument("暂不支持插入含属性定义的块");
}

void validateAnnotation(OdDbDatabase *db, const RenameBlock &op)
{
    block(db, op.name);
    newName(db, op.newName);
}

void validateAnnotation(OdDbDatabase *db, const DeleteBlock &op)
{
    // 不能只检查模型空间，布局、嵌套块和其他硬引用也可能在使用定义。
    OdDbObjectIdArray ids;
    ids.append(block(db, op.name));
    db->purge(ids);
    if (ids.isEmpty())
        throw std::invalid_argument("块仍被引用，不能删除");
}

Handle perform(OdDbDatabase *db, const AddText &op)
{
    auto t = OdDbText::createObject();
    t->setDatabaseDefaults(db);
    t->setTextStyle(textStyle(db));
    t->setPosition(point(op.text.position));
    t->setTextString(op.text.content.c_str());
    t->setHeight(op.text.height);
    t->setRotation(op.text.rotation);
    return append(db, t, op.layer);
}

Handle perform(OdDbDatabase *db, const SetText &op)
{
    auto t = OdDbText::cast(editable(db, op.handle, OdDb::kForWrite));
    t->setTextString(op.content.c_str());
    t->setHeight(op.height);
    t->setRotation(op.rotation);
    return op.handle;
}

Handle perform(OdDbDatabase *db, const AddDimension &op)
{
    const auto &v = op.dimension;
    // SDK 首次重算时隐式创建 Defpoints，默认不进入宿主撤销组。
    // 在本次事务内显式建层，撤销或脚本异常时图层表也必须还原。
    {
        OdDbLayerTablePtr table = db->getLayerTableId().safeOpenObject();
        if (!table->has(L"Defpoints"))
        {
            table->upgradeOpen();
            auto layer = OdDbLayerTableRecord::createObject();
            layer->setName(L"Defpoints");
            table->add(layer);
            layer->setIsPlottable(false);
        }
    }
    // 先入库再生成尺寸匿名块，保证 DWG 的 DIMENSION 能被其他 CAD 继续编辑。
    auto init = [&](OdDbDimension *d)
    {
        d->setDatabaseDefaults(db);
        d->setDimensionStyle(db->getDIMSTYLE());
        append(db, d, op.layer);
    };
    auto finish = [](OdDbDimension *d) -> Handle
    {
        d->useDefaultTextPosition();
        d->recomputeDimBlock();
        return d->handle();
    };
    if (v.kind == DimensionKind::Radius)
    {
        auto d = OdDbRadialDimension::createObject();
        init(d);
        d->setCenter(point(v.first));
        d->setChordPoint(point(v.second));
        d->setLeaderLength(v.leader);
        return finish(d);
    }
    if (v.kind == DimensionKind::Diameter)
    {
        auto d = OdDbDiametricDimension::createObject();
        init(d);
        d->setChordPoint(point(v.second));
        d->setFarChordPoint(point(v.first) + (point(v.first) - point(v.second)));
        d->setLeaderLength(v.leader);
        return finish(d);
    }
    auto place = [&](auto &d)
    {
        d->setXLine1Point(point(v.first));
        d->setXLine2Point(point(v.second));
        d->setDimLinePoint(point(v.location));
        return finish(d);
    };
    if (v.kind == DimensionKind::Linear)
    {
        auto d = OdDbRotatedDimension::createObject();
        init(d);
        d->setRotation(v.rotation);
        return place(d);
    }
    auto d = OdDbAlignedDimension::createObject();
    init(d);
    return place(d);
}

Handle perform(OdDbDatabase *db, const DefineBlock &op)
{
    OdDbBlockTablePtr table = db->getBlockTableId().safeOpenObject(OdDb::kForWrite);
    auto record = OdDbBlockTableRecord::createObject();
    record->setName(op.name.c_str());
    table->add(record);
    // 成员以基点为局部原点，保留源对象，不在原位置叠加一个参照。
    const auto shift = OdGeMatrix3d::translation(OdGePoint3d::kOrigin - point(op.base));
    for (auto id : op.members)
    {
        auto src = editable(db, id, OdDb::kForRead);
        OdDbEntityPtr copy;
        auto status = src->getTransformedCopy(shift, copy);
        if (status != eOk)
            throw OdError(status);
        if (copy.isNull())
            throw std::runtime_error("块成员复制失败");
        record->appendOdDbEntity(copy);
    }
    return record->handle();
}

Handle perform(OdDbDatabase *db, const InsertBlock &op)
{
    auto ref = OdDbBlockReference::createObject();
    ref->setDatabaseDefaults(db);
    ref->setBlockTableRecord(block(db, op.name));
    ref->setPosition(point(op.position));
    ref->setScaleFactors(OdGeScale3d(op.scale));
    ref->setRotation(op.rotation);
    return append(db, ref, op.layer);
}

Handle perform(OdDbDatabase *db, const RenameBlock &op)
{
    OdDbBlockTableRecordPtr b = block(db, op.name).safeOpenObject(OdDb::kForWrite);
    b->setName(op.newName.c_str());
    return b->handle();
}

Handle perform(OdDbDatabase *db, const DeleteBlock &op)
{
    validateAnnotation(db, op);
    OdDbBlockTableRecordPtr b = block(db, op.name).safeOpenObject(OdDb::kForWrite);
    auto id = b->handle();
    const auto status = b->erase();
    if (status != eOk)
        throw OdError(status);
    return id;
}
} // namespace pythonoda::oda::detail
