#include "solids.h"
#include "annotations.h"
#include <Db3dSolid.h>
#include <DbCircle.h>
#include <DbPolyline.h>
#include <DbRegion.h>
#include <Ge/GeExtents3d.h>
#include <cmath>

namespace pythonoda::oda::detail
{
namespace
{
void requireResult(OdResult result)
{
    if (result == eNotImplementedYet || result == eNotApplicable)
        throw std::runtime_error("当前 ODA 建模器不支持此操作，请检查 ODA 实体建模模块和授权");
    if (result != eOk)
        throw OdError(result);
}

void requireBody(const OdDb3dSolid *solid)
{
    if (!solid || solid->isNull())
        throw std::invalid_argument("运算结果为空，已取消本次建模");
    OdGeExtents3d ext;
    requireResult(solid->getGeomExtents(ext));
    if (!ext.isValidExtents())
        throw std::invalid_argument("无法确定实体范围，已取消本次建模");
}

OdDbEntityPtr profile(OdDbDatabase *db, Handle id)
{
    auto source = editable(db, id, OdDb::kForRead, true);
    auto poly = OdDbPolyline::cast(source);
    if (source->isA() != OdDbCircle::desc() && (poly.isNull() || !poly->isClosed()))
        throw std::invalid_argument("请选择一个圆或闭合的直线段多段线");
    checkPlanarEntity(source);
    return source;
}

OdDb3dSolidPtr body(OdDbDatabase *db, Handle id, OdDb::OpenMode mode, bool queryOnly = false)
{
    auto solid = OdDb3dSolid::cast(editable(db, id, mode, queryOnly));
    if (solid.isNull() || solid->isNull())
        throw std::invalid_argument("请选择有效的三维实体");
    return solid;
}

bool overlap(const OdDb3dSolid *first, const OdDb3dSolid *second)
{
    OdDb3dSolidPtr common;
    bool intersects = false;
    // 不要求内核创建公共实体。包围盒相交也可能是刀具位于已有通孔之内。
    requireResult(first->checkInterference(second, false, intersects, common));
    return intersects;
}

OdDb::BoolOperType nativeOperation(BooleanKind kind)
{
    switch (kind)
    {
    case BooleanKind::Unite:
        return OdDb::kBoolUnite;
    case BooleanKind::Subtract:
        return OdDb::kBoolSubtract;
    case BooleanKind::Intersect:
        return OdDb::kBoolIntersect;
    }
    throw std::invalid_argument("无效的实体布尔运算");
}
} // namespace

bool isSolid(const OdDbEntity *entity)
{
    return entity && entity->isA() == OdDb3dSolid::desc();
}

bool inspectSolid(const OdDbEntity *entity, EntityInfo &info)
{
    if (!isSolid(entity))
        return false;
    SolidInfo s;
    try
    {
        auto solid = OdDb3dSolid::cast(entity);
        OdGeExtents3d ext;
        if (solid->getGeomExtents(ext) == eOk && ext.isValidExtents())
        {
            const auto a = ext.minPoint(), b = ext.maxPoint();
            s.extents = Bounds3d{{a.x, a.y, a.z}, {b.x, b.y, b.z}};
        }
        double volume = 0, inertia[3], products[3], moments[3], radii[3];
        OdGeVector3d axes[3];
        OdGePoint3d centroid;
        if (solid->getMassProp(volume, centroid, inertia, products, moments, axes, radii, ext) == eOk && std::isfinite(volume) && volume > 0)
            s.volume = volume;
    }
    catch (const OdError &)
    {
        // 外部 DWG 的模型或质量属性可能无法解析，仍保留实体身份和已取得的字段。
    }
    info.geometry = s;
    return true;
}

void validateProfile(OdDbDatabase *db, const ExtrudeProfile &op)
{
    validateExtrusion(op.height);
    profile(db, op.profile);
}

bool interferes(OdDbDatabase *db, Handle first, Handle second)
{
    if (first == second)
        throw std::invalid_argument("请指定两个不同的三维实体");
    auto a = body(db, first, OdDb::kForRead, true);
    auto b = body(db, second, OdDb::kForRead, true);
    return overlap(a, b);
}

void validateOperands(OdDbDatabase *db, const CombineSolids &op)
{
    if (op.target == op.tool)
        throw std::invalid_argument("主体和工具体不能是同一个对象");
    nativeOperation(op.kind);
    auto target = body(db, op.target, OdDb::kForRead);
    auto tool = body(db, op.tool, OdDb::kForRead);
    // 单次差集应在打开撤销记录前拒绝无效切割，保留尚未重做的历史。
    if (op.kind != BooleanKind::Unite && !overlap(target, tool))
        throw std::invalid_argument("主体与工具体没有重叠体积，已保留两个实体");
}

Handle perform(OdDbDatabase *db, const AddSolid &op)
{
    const auto center = bounds(op.shape).center();
    auto solid = OdDb3dSolid::createObject();
    solid->setDatabaseDefaults(db);
    if (auto *box = std::get_if<Box>(&op.shape))
        requireResult(solid->createBox(box->length, box->width, box->height));
    else if (auto *c = std::get_if<Cylinder>(&op.shape))
        requireResult(solid->createFrustum(c->height, c->radius, c->radius, c->radius));
    else
        requireResult(solid->createSphere(std::get<Sphere>(op.shape).radius));
    // SDK 基本体以原点为中心。只平移一次，避免圆柱底面偏离用户指定的高程。
    requireResult(solid->transformBy(OdGeMatrix3d::translation({center.x, center.y, center.z})));
    requireBody(solid);
    return append(db, solid, op.layer);
}

Handle perform(OdDbDatabase *db, const ExtrudeProfile &op)
{
    OdRxObjectPtrArray curves, regions;
    curves.append(profile(db, op.profile)->clone());
    requireResult(OdDbRegion::createFromCurves(curves, regions));
    if (regions.size() != 1)
        throw std::invalid_argument("轮廓必须形成一个不自交的封闭区域");
    auto region = OdDbRegion::cast(regions[0]);
    if (region.isNull())
        throw std::invalid_argument("无法从所选轮廓生成面域");
    OdGeVector3d normal;
    requireResult(region->getNormal(normal));
    auto solid = OdDb3dSolid::createObject();
    solid->setDatabaseDefaults(db);
    // 顺时针轮廓的面域法向可能朝下。正高度始终沿世界坐标 +Z。
    requireResult(solid->extrude(region, normal.z < 0 ? -op.height : op.height));
    requireBody(solid);
    return append(db, solid, op.layer);
}

Handle perform(OdDbDatabase *db, const RotateSolid &op)
{
    auto solid = body(db, op.handle, OdDb::kForWrite);
    const auto axis = rotationAxis(op.first, op.second, op.degrees);
    const auto angle = std::remainder(op.degrees, 360.0) * pi / 180;
    const auto matrix = OdGeMatrix3d::rotation(angle, {axis.x, axis.y, axis.z}, {op.first.x, op.first.y, op.first.z});
    requireResult(solid->transformBy(matrix));
    requireBody(solid);
    return op.handle;
}

Handle perform(OdDbDatabase *db, const CombineSolids &op)
{
    auto target = body(db, op.target, OdDb::kForWrite);
    auto tool = body(db, op.tool, OdDb::kForWrite);
    // 内核可能消耗第二个操作数。交给内核的是副本，成功后才在同一事务里移除工具体。
    auto operand = OdDb3dSolid::cast(tool->clone());
    if (operand.isNull())
        throw std::runtime_error("无法复制布尔运算工具体");
    requireResult(target->booleanOper(nativeOperation(op.kind), operand));
    requireBody(target);
    requireResult(tool->erase());
    return op.target;
}
} // namespace pythonoda::oda::detail
