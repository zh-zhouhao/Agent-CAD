#include <algorithm>
#include <cmath>
#include <agentcad/core/model_snapshot.h>
#include <locale>
#include <sstream>

namespace agentcad
{
namespace
{
/// 用图形距离容差比较两个数值。
/// @param a 基准数值。
/// @param b 待比较数值。
bool near(double a, double b)
{
    return std::abs(a - b) <= distanceTolerance;
}

/// 逐分量比较具有 X、Y、Z 的坐标值。
/// @tparam T 提供 x、y、z 分量的坐标类型。
/// @param a 基准坐标。
/// @param b 待比较坐标。
template <class T> bool sameCoordinates(const T &a, const T &b)
{
    return near(a.x, b.x) && near(a.y, b.y) && near(a.z, b.z);
}

/// 对比两实体的几何类型和相应属性。
/// @param a 基准实体。
/// @param b 待比较实体。
bool sameGeometry(const EntityInfo &a, const EntityInfo &b)
{
    if (a.geometry.index() != b.geometry.index() || !near(a.thickness, b.thickness))
        return false;
    if (const auto *line = std::get_if<Line>(&a.geometry))
    {
        const auto &other = std::get<Line>(b.geometry);
        return sameCoordinates(line->start, other.start) && sameCoordinates(line->end, other.end) && sameCoordinates(line->normal, other.normal);
    }
    if (const auto *circle = std::get_if<Circle>(&a.geometry))
    {
        const auto &other = std::get<Circle>(b.geometry);
        return sameCoordinates(circle->center, other.center) && near(circle->radius, other.radius) && sameCoordinates(circle->normal, other.normal);
    }
    if (const auto *arc = std::get_if<Arc>(&a.geometry))
    {
        const auto &other = std::get<Arc>(b.geometry);
        return sameCoordinates(arc->center, other.center) && near(arc->radius, other.radius) && sameCoordinates(arc->normal, other.normal) &&
               near(std::remainder(arc->start - other.start, 2 * pi), 0) && near(arc->sweep, other.sweep);
    }
    if (const auto *path = std::get_if<Polyline>(&a.geometry))
    {
        const auto &other = std::get<Polyline>(b.geometry);
        return path->closed == other.closed && sameCoordinates(path->normal, other.normal) &&
               std::equal(path->points.begin(), path->points.end(), other.points.begin(), other.points.end(), sameCoordinates<Point3d>) &&
               std::equal(path->bulges.begin(), path->bulges.end(), other.bulges.begin(), other.bulges.end(), near) &&
               std::equal(path->widths.begin(), path->widths.end(), other.widths.begin(), other.widths.end(), near);
    }
    // 在角度周期内比较两个方向是否近似相等。
    // 参数 x 为第一个弧度角，y 为第二个弧度角。
    auto angle = [](double x, double y) { return near(std::remainder(x - y, 2 * pi), 0); };
    if (const auto *t = std::get_if<TextLabel>(&a.geometry))
    {
        const auto &o = std::get<TextLabel>(b.geometry);
        return t->content == o.content && near(t->height, o.height) && angle(t->rotation, o.rotation) && sameCoordinates(t->position, o.position) &&
               sameCoordinates(t->normal, o.normal);
    }
    if (const auto *t = std::get_if<Dimension>(&a.geometry))
    {
        const auto &o = std::get<Dimension>(b.geometry);
        return t->kind == o.kind && sameCoordinates(t->first, o.first) && sameCoordinates(t->second, o.second) &&
               sameCoordinates(t->location, o.location) && angle(t->rotation, o.rotation) && near(t->leader, o.leader) &&
               sameCoordinates(t->normal, o.normal);
    }
    if (const auto *t = std::get_if<BlockInstance>(&a.geometry))
    {
        const auto &o = std::get<BlockInstance>(b.geometry);
        return t->name == o.name && sameCoordinates(t->position, o.position) && sameCoordinates(t->scale, o.scale) &&
               angle(t->rotation, o.rotation) && sameCoordinates(t->normal, o.normal);
    }
    if (const auto *s = std::get_if<SolidInfo>(&a.geometry))
    {
        const auto &o = std::get<SolidInfo>(b.geometry);
        if (s->extents.has_value() != o.extents.has_value() || s->volume.has_value() != o.volume.has_value())
            return false;
        if (s->extents && (!sameCoordinates(s->extents->minimum, o.extents->minimum) || !sameCoordinates(s->extents->maximum, o.extents->maximum)))
            return false;
        return !s->volume || std::abs(*s->volume - *o.volume) <= distanceTolerance * std::max(std::abs(*s->volume), std::abs(*o.volume));
    }
    return true;
}
} // namespace

/// 将完整对象句柄格式化为大写十六进制。
/// @param handle 文档内的 64 位句柄。
std::string formatHandle(Handle handle)
{
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::uppercase << std::hex << handle;
    return out.str();
}

/// 返回标注显示的线性距离、半径或直径。
double Dimension::measurement() const
{
    const double dx = second.x - first.x, dy = second.y - first.y;
    if (kind == DimensionKind::Linear)
        return std::abs(dx * std::cos(rotation) + dy * std::sin(rotation));
    return std::hypot(dx, dy) * (kind == DimensionKind::Diameter ? 2 : 1);
}

/// 根据几何变体返回命令和脚本使用的实体类型名。
std::wstring EntityInfo::type() const
{
    if (std::holds_alternative<Line>(geometry))
        return L"LINE";
    if (std::holds_alternative<Circle>(geometry))
        return L"CIRCLE";
    if (std::holds_alternative<Polyline>(geometry))
        return L"POLYLINE";
    if (std::holds_alternative<Arc>(geometry))
        return L"ARC";
    if (std::holds_alternative<TextLabel>(geometry))
        return L"TEXT";
    if (std::holds_alternative<Dimension>(geometry))
        return L"DIMENSION";
    if (std::holds_alternative<BlockInstance>(geometry))
        return L"INSERT";
    if (std::holds_alternative<SolidInfo>(geometry))
        return L"3DSOLID";
    return {};
}

// 这里判断的是二维编辑支持的 XY 几何。高度、法向和线宽等原始数据仍可保存在快照中。
/// 判断实体是否符合当前二维制图的几何约定。
bool EntityInfo::planar() const
{
    if (thickness != 0)
        return false;
    // 检查法向是否与正 Z 轴一致。
    // 参数 n 为几何法向。
    auto upright = [](Vector3d n) { return n.x == 0 && n.y == 0 && n.z == 1; };
    if (auto *line = std::get_if<Line>(&geometry))
        return line->start.z == 0 && line->end.z == 0 && upright(line->normal);
    if (auto *circle = std::get_if<Circle>(&geometry))
        return circle->center.z == 0 && upright(circle->normal);
    if (auto *arc = std::get_if<Arc>(&geometry))
        return arc->center.z == 0 && upright(arc->normal);
    if (auto *path = std::get_if<Polyline>(&geometry))
        return upright(path->normal) && path->bulges.empty() && path->widths.empty() &&
               // 检查折线的每个顶点是否位于 XY 平面。
               // 参数 p 为折线顶点。
               std::all_of(path->points.begin(), path->points.end(), [](auto p) { return p.z == 0; });
    if (auto *t = std::get_if<TextLabel>(&geometry))
        return t->position.z == 0 && upright(t->normal);
    if (auto *t = std::get_if<Dimension>(&geometry))
        return t->first.z == 0 && t->second.z == 0 && t->location.z == 0 && upright(t->normal);
    if (auto *t = std::get_if<BlockInstance>(&geometry))
        return t->position.z == 0 && upright(t->normal);
    return false;
}

/// 判断对象和所属图层是否允许视口查询。
/// @param handle 待查实体句柄。
bool ModelSnapshot::visible(Handle handle) const
{
    const auto found = entities.find(handle);
    if (found == entities.end() || !found->second.visible)
        return false;
    const auto layer = layers.find(found->second.layer);
    return layer != layers.end() && !layer->second.off && !layer->second.frozen;
}

/// 比较快照的持久对象和属性，返回首个不一致的诊断。
/// @param expected 预期快照。
/// @param actual 实际快照。
std::string firstDifference(const ModelSnapshot &expected, const ModelSnapshot &actual)
{
    if (expected.insertionUnits != actual.insertionUnits)
        return "Document units changed";
    if (expected.currentLayer != actual.currentLayer)
        return "Current layer changed";
    if (expected.layers.size() != actual.layers.size())
        return "Layer count changed from " + std::to_string(expected.layers.size()) + " to " + std::to_string(actual.layers.size());
    for (const auto &[name, layer] : expected.layers)
    {
        const auto found = actual.layers.find(name);
        if (found == actual.layers.end())
            return "Layer missing";
        const auto &other = found->second;
        if (layer.locked != other.locked || layer.off != other.off || layer.frozen != other.frozen)
            return "Layer flags changed";
    }
    if (expected.blocks.size() != actual.blocks.size())
        return "Block count changed";
    for (const auto &[name, b] : expected.blocks)
    {
        auto it = actual.blocks.find(name);
        if (it == actual.blocks.end() || b.handle != it->second.handle || b.references != it->second.references ||
            b.attributes != it->second.attributes || !sameCoordinates(b.origin, it->second.origin))
            return "Block changed 0x" + formatHandle(b.handle);
    }
    if (expected.entities.size() != actual.entities.size())
        return "Model space entity count changed from " + std::to_string(expected.entities.size()) + " to " + std::to_string(actual.entities.size());
    for (const auto &[handle, entity] : expected.entities)
    {
        const auto found = actual.entities.find(handle);
        if (found == actual.entities.end())
            return "Missing entity 0x" + formatHandle(handle);
        const auto &other = found->second;
        if (entity.geometry.index() != other.geometry.index() || entity.layer != other.layer || entity.visible != other.visible)
            return "Type, layer or visibility changed for entity 0x" + formatHandle(handle);
        if (!sameGeometry(entity, other))
            return "Geometry changed for entity 0x" + formatHandle(handle);
    }
    return {};
}
} // namespace agentcad
