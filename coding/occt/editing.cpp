#include "model.h"
#include <algorithm>
#include <cmath>
#include <set>

namespace agentcad::occt
{
namespace
{
/// 按不区分大小写的名称查找关联容器中的条目。
/// @tparam M 从名称映射到项目数据的容器类型。
/// @param items 待查询的容器。
/// @param name 要匹配的名称。
template <class M> auto named(M &items, const std::wstring &name)
{
    auto key = QString::fromStdWString(name);
    return std::find_if(items.begin(), items.end(),
                        // 按不区分大小写的方式比较条目名称。
                        // 参数 entry 为待比较的名称映射条目。
                        [&](const auto &entry) { return key.compare(QString::fromStdWString(entry.first), Qt::CaseInsensitive) == 0; });
}

/// 用传入的几何和所属图层构造实体快照。
/// @tparam T 可存入实体几何变体的值类型。
/// @param value 实体几何值。
/// @param layer 所属图层名称。
template <class T> EntityInfo entity(T value, const std::wstring &layer)
{
    EntityInfo e{layer, std::move(value)};
    validate(e);
    return e;
}

/// 原位更新平面几何的坐标、角度及镜像方向。
/// @param e 将被更新的实体。
/// @param base 平面变换基点。
/// @param theta 旋转角，单位为弧度。
/// @param d 追加的平移向量。
/// @param mirror 是否在旋转前反转局部 Y 分量。
void planarTransform(EntityInfo &e, Point3d base, double theta, Vector3d d, bool mirror)
{
    if (d.z != 0)
        throw std::invalid_argument("平面对象不能沿 Z 轴移动");
    // 围绕基点应用可选镜像、旋转和平移，原地更新模型点。
    // 参数 p 为待变换的坐标引用。
    auto point = [&](Point3d &p)
    {
        double x = p.x - base.x, y = (p.y - base.y) * (mirror ? -1 : 1);
        p = {base.x + d.x + x * std::cos(theta) - y * std::sin(theta), base.y + d.y + x * std::sin(theta) + y * std::cos(theta)};
    };
    // 应用可选镜像及旋转，返回归一化后的角度。
    // 参数 a 为待变换的弧度角。
    auto angle = [&](double a) { return positiveAngle(theta + (mirror ? -a : a)); };
    std::visit(
        // 根据几何类型更新坐标和朝向，保持镜像后的圆弧参数有效。
        // 参数 v 为就地变换的平面几何。
        [&](auto &v)
        {
            using T = std::decay_t<decltype(v)>;
            if constexpr (std::is_same_v<T, Line>)
            {
                point(v.start);
                point(v.end);
            }
            else if constexpr (std::is_same_v<T, Circle>)
                point(v.center);
            else if constexpr (std::is_same_v<T, Arc>)
            {
                point(v.center);
                // 镜像会反转圆弧方向。取原终点作新起点，保持扫角为正。
                v.start = angle(v.start + (mirror ? v.sweep : 0));
            }
            else if constexpr (std::is_same_v<T, Polyline>)
            {
                for (auto &p : v.points)
                    point(p);
            }
            else if constexpr (std::is_same_v<T, BlockInstance>)
            {
                point(v.position);
                v.rotation = angle(v.rotation);
                if (mirror)
                    v.scale.y = -v.scale.y;
            }
            else
            {
                if (mirror)
                    throw std::invalid_argument("镜像支持平面曲线和块参照");
                if constexpr (std::is_same_v<T, TextLabel>)
                {
                    point(v.position);
                    v.rotation = angle(v.rotation);
                }
                else if constexpr (std::is_same_v<T, Dimension>)
                {
                    point(v.first);
                    point(v.second);
                    point(v.location);
                    v.rotation = angle(v.rotation);
                }
                else
                    throw std::invalid_argument("无法变换此对象");
            }
        },
        e.geometry);
    validate(e);
}
} // namespace

/// 拒绝非有限或带高程的平面实体坐标。
/// @param p 待校验的坐标。
void checkPoint(Point3d p)
{
    if (!std::isfinite(p.x) || !std::isfinite(p.y) || p.z != 0)
        throw std::invalid_argument("请使用有效平面坐标");
}

/// 校验图层或块名称能否存入工程。
/// @param name 待检查的名称。
void validateName(const std::wstring &name)
{
    if (name.size() > 255 || QString::fromStdWString(name).trimmed().isEmpty() || name.find_first_of(L"<>/\\\":;?*|=,") != std::wstring::npos ||
        // 查找名称中的控制字符。
        // 参数 c 为候选名称里的单个字符。
        std::any_of(name.begin(), name.end(), [](wchar_t c) { return c < 32; }))
        throw std::invalid_argument("图层或块名无效");
}

/// 按实体的几何类型校验可保存及可编辑数据。
/// @param e 待校验的实体描述。
void validate(const EntityInfo &e)
{
    if (!e.planar() && !std::holds_alternative<SolidInfo>(e.geometry))
        throw std::invalid_argument("不支持该图元或法向");
    std::visit(
        // 按照具体几何类型验证坐标、尺寸和文字等数据。
        // 参数 v 为待验证的几何值。
        [](const auto &v)
        {
            using T = std::decay_t<decltype(v)>;
            if constexpr (std::is_same_v<T, TextLabel>)
            {
                checkPoint(v.position);
                if (QString::fromStdWString(v.content).trimmed().isEmpty() || v.content.size() > 255 ||
                    v.content.find_first_of(L"\n\r\0", 0, 3) != std::wstring::npos || !(v.height > 0) || !std::isfinite(v.height) ||
                    !std::isfinite(v.rotation))
                    throw std::invalid_argument("请输入有效的单行文字、字高及角度");
            }
            else if constexpr (std::is_same_v<T, Dimension>)
            {
                checkPoint(v.first);
                checkPoint(v.second);
                checkPoint(v.location);
                if (v.kind < DimensionKind::Aligned || v.kind > DimensionKind::Diameter || !std::isfinite(v.rotation) || !std::isfinite(v.leader) ||
                    v.leader < 0 || !std::isfinite(v.measurement()) || v.measurement() <= distanceTolerance)
                    throw std::invalid_argument("尺寸标注无效");
            }
            else if constexpr (std::is_same_v<T, BlockInstance>)
            {
                checkPoint(v.position);
                validateName(v.name);
                validateDisplacement(v.scale);
                if (v.scale.x <= 0 || std::abs(v.scale.y) != v.scale.x || v.scale.z != v.scale.x || !std::isfinite(v.rotation))
                    throw std::invalid_argument("块比例或旋转角无效");
            }
            else if constexpr (std::is_same_v<T, SolidInfo>)
            {
                if (!v.extents || !v.volume)
                    throw std::invalid_argument("缺少实体测量值");
            }
            else if constexpr (std::is_same_v<T, std::monostate>)
                throw std::invalid_argument("缺少几何");
            else
                validatePlanar(v);
        },
        e.geometry);
}

/// 检查目标图层存在、可见且未锁定。
/// @param layer 待写入图层名。
void Model::writable(const std::wstring &layer) const
{
    auto it = data.layers.find(layer);
    if (it == data.layers.end() || it->second.locked || it->second.off || it->second.frozen)
        throw std::invalid_argument("图层不存在、已锁定或已隐藏");
}

/// 取出可见实体，并按需检查其图层可写。
/// @param id 实体句柄。
/// @param write 是否要求可写。
const EntityInfo &Model::get(Handle id, bool write) const
{
    if (!data.visible(id))
        throw std::invalid_argument("请选择存在且可见的对象");
    const auto &e = data.entities.at(id);
    if (write)
        writable(e.layer);
    return e;
}

/// 校验对象类型后返回原生空间拓扑。
/// @param id 三维实体句柄。
/// @param write 是否要求可写。
const TopoDS_Shape &Model::solid(Handle id, bool write) const
{
    get(id, write);
    if (!shapes.count(id))
        throw std::invalid_argument("请选择三维实体");
    return shapes.at(id);
}

/// 在当前暂存模型上执行编辑，维护快照、拓扑、块引用和句柄分配。
/// @param changes 按顺序执行的编辑请求。
/// @param next 下一个可分配的持久句柄，执行中推进。
std::vector<Handle> Model::edit(const std::vector<Edit> &changes, Handle &next)
{
    std::vector<Handle> ids;
    // 在待提交模型中分配下一个对象句柄，编号耗尽时终止编辑。
    auto allocate = [&]()
    {
        if (next == UINT64_MAX)
            throw std::overflow_error("对象编号已耗尽");
        return next++;
    };
    // 校验图层可写，更新块引用计数并登记新实体。
    // 参数 e 为将移入模型的实体数据。
    auto append = [&](EntityInfo e)
    {
        writable(e.layer);
        if (auto b = std::get_if<BlockInstance>(&e.geometry))
            ++data.blocks.at(b->name).references;
        const auto id = allocate();
        data.entities.emplace(id, std::move(e));
        return id;
    };
    // 实体快照存测量值，OCCT 拓扑另存；新增和更新都用同一对象句柄关联两者。
    // 测量新实体并用同一编号登记几何信息和 OCCT 形状。
    // 参数 s 为新实体的 OCCT 形状，layer 为新实体所属图层。
    auto addSolid = [&](TopoDS_Shape s, const std::wstring &layer)
    {
        const auto id = append(entity(measure(s), layer));
        shapes.emplace(id, std::move(s));
        return id;
    };
    // 更新指定实体的测量信息与内核形状，沿用原有编号。
    // 参数 id 为待更新实体的句柄，s 为编辑后的 OCCT 形状。
    auto updateSolid = [&](Handle id, TopoDS_Shape s)
    {
        data.entities.at(id).geometry = measure(s);
        shapes.at(id) = std::move(s);
        return id;
    };
    for (const auto &change : changes)
    {
        if (std::holds_alternative<OffsetEntity>(change) || std::holds_alternative<TrimEntity>(change))
        {
            if (changes.size() != 1)
                throw std::invalid_argument("偏移或修剪每次只处理一条源曲线");
            auto pieces = curves(change);
            auto it = pieces.begin();
            if (auto trim = std::get_if<TrimEntity>(&change))
            {
                // 修剪后的第一段沿用原句柄，其余保留段作为新对象追加。
                data.entities.at(trim->handle) = *it++;
                ids.push_back(trim->handle);
            }
            for (; it != pieces.end(); ++it)
                ids.push_back(append(*it));
            continue;
        }
        ids.push_back(std::visit(
            // 将当前编辑分派到对应的图层、平面图元或实体操作。
            // 参数 op 为编辑变体中实际生效的操作。
            [&](const auto &op) -> Handle
            {
                using T = std::decay_t<decltype(op)>;
                if constexpr (std::is_same_v<T, CreateLayer>)
                {
                    validateName(op.name);
                    if (named(data.layers, op.name) != data.layers.end())
                        throw std::invalid_argument("图层已存在");
                    data.layers[op.name] = {};
                    return layerIds[op.name] = allocate();
                }
                else if constexpr (std::is_same_v<T, SetLayerFlag>)
                {
                    auto it = named(data.layers, op.name);
                    if (it == data.layers.end())
                        throw std::invalid_argument("图层不存在");
                    (op.flag == LayerFlag::Locked ? it->second.locked : it->second.off) = op.value;
                    return layerIds.at(it->first);
                }
                else if constexpr (std::is_same_v<T, AddLine>)
                    return append(entity(op.line, op.layer));
                else if constexpr (std::is_same_v<T, AddCircle>)
                    return append(entity(op.circle, op.layer));
                else if constexpr (std::is_same_v<T, AddArc>)
                    return append(entity(op.arc, op.layer));
                else if constexpr (std::is_same_v<T, AddPolyline>)
                    return append(entity(op.path, op.layer));
                else if constexpr (std::is_same_v<T, AddText>)
                    return append(entity(op.text, op.layer));
                else if constexpr (std::is_same_v<T, AddDimension>)
                    return append(entity(op.dimension, op.layer));
                else if constexpr (std::is_same_v<T, AddSolid>)
                    return addSolid(primitive(op.shape), op.layer);
                else if constexpr (std::is_same_v<T, ExtrudeProfile>)
                    return addSolid(extrude(get(op.profile, false), op.height), op.layer);
                else if constexpr (std::is_same_v<T, ScaleSolid>)
                {
                    const auto &shape = solid(op.handle);
                    const auto &box = std::get<SolidInfo>(data.entities.at(op.handle).geometry).extents;
                    return updateSolid(op.handle, scaleSolid(shape, box.value(), op.factors));
                }
                else if constexpr (std::is_same_v<T, RotateSolid>)
                    return updateSolid(op.handle, rotate(solid(op.handle), op.first, op.second, op.degrees));
                else if constexpr (std::is_same_v<T, CombineSolids>)
                {
                    if (op.target == op.tool)
                        throw std::invalid_argument("主体和工具体不能相同");
                    updateSolid(op.target, combine(solid(op.target), solid(op.tool), op.kind));
                    shapes.erase(op.tool);
                    data.entities.erase(op.tool);
                    return op.target;
                }
                else if constexpr (std::is_same_v<T, DefineBlock>)
                {
                    validateName(op.name);
                    checkPoint(op.base);
                    if (op.members.empty() || named(data.blocks, op.name) != data.blocks.end())
                        throw std::invalid_argument("块名已存在或未选中对象");
                    const auto id = allocate();
                    std::set<Handle> seen;
                    for (const auto member : op.members)
                    {
                        const auto &item = get(member, false);
                        if (!seen.insert(member).second || !item.planar() || std::holds_alternative<Dimension>(item.geometry) ||
                            std::holds_alternative<BlockInstance>(item.geometry))
                            throw std::invalid_argument("请使用不重复的曲线或单行文字定义块");
                        definitions[id].push_back(item);
                    }
                    data.blocks[op.name] = {id, op.base};
                    return id;
                }
                else if constexpr (std::is_same_v<T, InsertBlock> || std::is_same_v<T, RenameBlock> || std::is_same_v<T, DeleteBlock>)
                {
                    auto it = named(data.blocks, op.name);
                    if (it == data.blocks.end())
                        throw std::invalid_argument("找不到指定的块定义");
                    auto block = it->second;
                    if constexpr (std::is_same_v<T, InsertBlock>)
                        return append(entity(BlockInstance{it->first, op.position, {op.scale, op.scale, op.scale}, op.rotation}, op.layer));
                    else if constexpr (std::is_same_v<T, RenameBlock>)
                    {
                        validateName(op.newName);
                        auto other = named(data.blocks, op.newName);
                        if (other != data.blocks.end() && other != it)
                            throw std::invalid_argument("块名已存在");
                        for (auto &[key, e] : data.entities)
                            if (auto b = std::get_if<BlockInstance>(&e.geometry); b && b->name == it->first)
                                b->name = op.newName;
                        data.blocks.erase(it);
                        data.blocks[op.newName] = block;
                        return block.handle;
                    }
                    else
                    {
                        if (block.references)
                            throw std::invalid_argument("块仍被引用，不能删除");
                        definitions.erase(block.handle);
                        data.blocks.erase(it);
                        return block.handle;
                    }
                }
                else
                {
                    get(op.handle);
                    auto &e = data.entities.at(op.handle);
                    if constexpr (std::is_same_v<T, ChangeLayer>)
                    {
                        writable(op.layer);
                        e.layer = op.layer;
                    }
                    else if constexpr (std::is_same_v<T, SetGeometry>)
                    {
                        std::visit(
                            // 确认类型保持一致并验证新几何，再替换实体属性。
                            // 参数 v 为拟写入的平面几何。
                            [&](auto v)
                            {
                                if (!std::holds_alternative<decltype(v)>(e.geometry))
                                    throw std::invalid_argument("不能改变图元类型");
                                validatePlanar(v);
                                e.geometry = v;
                            },
                            op.geometry);
                    }
                    else if constexpr (std::is_same_v<T, SetText>)
                    {
                        auto t = std::get_if<TextLabel>(&e.geometry);
                        if (!t)
                            throw std::invalid_argument("请选择单行文字");
                        t->content = op.content;
                        t->height = op.height;
                        t->rotation = op.rotation;
                        validate(e);
                    }
                    else if constexpr (std::is_same_v<T, EraseEntity>)
                    {
                        if (auto b = std::get_if<BlockInstance>(&e.geometry))
                            --data.blocks.at(b->name).references;
                        shapes.erase(op.handle);
                        data.entities.erase(op.handle);
                    }
                    else if constexpr (std::is_same_v<T, MirrorEntity>)
                    {
                        validatePlanar(Line{op.first, op.second});
                        auto copy = e;
                        planarTransform(copy, op.first, 2 * std::atan2(op.second.y - op.first.y, op.second.x - op.first.x), {}, true);
                        return append(std::move(copy));
                    }
                    else if constexpr (std::is_same_v<T, CopyEntity> || std::is_same_v<T, MoveEntity> || std::is_same_v<T, RotateEntity>)
                    {
                        Point3d base{};
                        double degrees = 0;
                        Vector3d delta{};
                        if constexpr (!std::is_same_v<T, MoveEntity>)
                        {
                            base = op.base;
                            degrees = op.degrees;
                        }
                        if constexpr (!std::is_same_v<T, RotateEntity>)
                            delta = op.delta;
                        validateDisplacement(delta);
                        checkPoint(base);
                        if (!std::isfinite(degrees))
                            throw std::invalid_argument("请输入有限角度");
                        if (shapes.count(op.handle))
                        {
                            auto s = transform(shapes.at(op.handle), base, degrees, delta);
                            if constexpr (std::is_same_v<T, CopyEntity>)
                                return addSolid(s, e.layer);
                            else
                                return updateSolid(op.handle, s);
                        }
                        auto copy = e;
                        planarTransform(copy, base, std::remainder(degrees, 360.0) * (pi / 180), delta, false);
                        if constexpr (std::is_same_v<T, CopyEntity>)
                            return append(std::move(copy));
                        else
                            e = std::move(copy);
                    }
                    if constexpr (!std::is_same_v<T, MirrorEntity> && !std::is_same_v<T, CopyEntity>)
                        return op.handle;
                }
            },
            change));
    }
    return ids;
}
} // namespace agentcad::occt
