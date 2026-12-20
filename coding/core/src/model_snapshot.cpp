#include <absl/strings/ascii.h>
#include <absl/strings/str_cat.h>
#include <cmath>
#include <pythonoda/core/model_snapshot.h>

namespace pythonoda
{
namespace
{
bool near(double a, double b)
{
    return std::abs(a - b) <= distanceTolerance;
}

template <class T> bool sameCoordinates(const T &a, const T &b)
{
    return near(a.x, b.x) && near(a.y, b.y) && near(a.z, b.z);
}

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
    // 未解析的实体只比对类型、句柄和所属图层，不能据此判定块、文字和代理对象完全保真。
    return true;
}
} // namespace

std::string formatHandle(Handle handle)
{
    return absl::AsciiStrToUpper(absl::StrCat(absl::Hex(handle)));
}

bool EntityInfo::planar() const
{
    if (thickness != 0)
        return false;
    auto upright = [](Vector3d n) { return n.x == 0 && n.y == 0 && n.z == 1; };
    if (auto *line = std::get_if<Line>(&geometry))
        return line->start.z == 0 && line->end.z == 0 && upright(line->normal);
    if (auto *circle = std::get_if<Circle>(&geometry))
        return circle->center.z == 0 && upright(circle->normal);
    return false;
}

bool ModelSnapshot::visible(Handle handle) const
{
    const auto found = entities.find(handle);
    if (found == entities.end() || !found->second.visible)
        return false;
    const auto layer = layers.find(found->second.layer);
    return layer != layers.end() && !layer->second.off && !layer->second.frozen;
}

std::string firstDifference(const ModelSnapshot &expected, const ModelSnapshot &actual)
{
    if (expected.insertionUnits != actual.insertionUnits)
        return "Drawing units changed";
    if (expected.currentLayer != actual.currentLayer)
        return "Current layer changed";
    if (expected.layers.size() != actual.layers.size())
        return absl::StrCat("Layer count changed from ", expected.layers.size(), " to ", actual.layers.size());
    for (const auto &[name, layer] : expected.layers)
    {
        const auto found = actual.layers.find(name);
        if (found == actual.layers.end())
            return "Layer missing";
        const auto &other = found->second;
        if (layer.locked != other.locked || layer.off != other.off || layer.frozen != other.frozen)
            return "Layer flags changed";
    }
    if (expected.entities.size() != actual.entities.size())
        return absl::StrCat("Model space entity count changed from ", expected.entities.size(), " to ", actual.entities.size());
    for (const auto &[handle, entity] : expected.entities)
    {
        const auto found = actual.entities.find(handle);
        if (found == actual.entities.end())
            return absl::StrCat("Missing entity 0x", formatHandle(handle));
        const auto &other = found->second;
        if (entity.type != other.type || entity.layer != other.layer || entity.visible != other.visible)
            return absl::StrCat("Type, layer or visibility changed for entity 0x", formatHandle(handle));
        if (!sameGeometry(entity, other))
            return absl::StrCat("Geometry changed for entity 0x", formatHandle(handle));
    }
    return {};
}
} // namespace pythonoda
