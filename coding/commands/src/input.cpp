#include <agentcad/commands/input.h>
#include <cmath>
#include <stdexcept>

namespace agentcad::input
{
/// 将文本解析成有限实数，格式错误时抛出异常。
/// @param text 数字文本。
double number(const QString &text)
{
    bool ok = false;
    const auto value = text.toDouble(&ok);
    if (!ok || !std::isfinite(value))
        throw std::invalid_argument("请输入有限数值");
    return value;
}

/// 解析逗号分隔的二维坐标。
/// @param text x,y 格式的文本。
Point3d point(const QString &text)
{
    const auto values = text.split(',');
    if (values.size() != 2)
        throw std::invalid_argument("坐标格式为 x,y");
    return {number(values[0]), number(values[1])};
}

/// 解析空间坐标，并允许省略为零的 Z 分量。
/// @param text x,y 或 x,y,z 格式的文本。
Point3d spatialPoint(const QString &text)
{
    const auto values = text.split(',');
    if (values.size() == 2)
        return point(text);
    if (values.size() != 3)
        throw std::invalid_argument("空间坐标格式为 x,y,z");
    return {number(values[0]), number(values[1]), number(values[2])};
}

/// 将标准视图命令转换为相机角度。
/// @param name 视图命令名。
std::optional<ViewAngles> viewPreset(const QString &name)
{
    if (name == "VTOP")
        return ViewAngles{};
    if (name == "VFRONT")
        return ViewAngles{0, 0};
    if (name == "VRIGHT")
        return ViewAngles{pi / 2, 0};
    if (name == "VBACK")
        return ViewAngles{pi, 0};
    if (name == "VLEFT")
        return ViewAngles{-pi / 2, 0};
    if (name == "VBOTTOM")
        return ViewAngles{0, -pi / 2};
    if (name == "VISO")
        return ViewAngles::isometric();
    return {};
}

/// 把三维建模命令转换为编辑请求，未匹配时返回空值。
/// @param parts 已拆分的命令词和参数。
/// @param selection 供选集型命令使用的当前选集。
/// @param layer 新建对象的目标图层。
std::optional<Edit> modeling(const QStringList &parts, const std::set<Handle> &selection, const std::wstring &layer)
{
    const auto op = parts.value(0).toUpper();
    // 通过包围盒计算校验实体参数，再构造当前图层上的添加操作。
    // 参数 shape 为待创建的三维几何类型及尺寸。
    auto create = [&](Primitive shape)
    {
        bounds(shape);
        return AddSolid{shape, layer};
    };
    if (op == "BOX" && parts.size() == 5)
        return create(Box{spatialPoint(parts[1]), number(parts[2]), number(parts[3]), number(parts[4])});
    if (op == "CYLINDER" && parts.size() == 4)
        return create(Cylinder{spatialPoint(parts[1]), number(parts[2]), number(parts[3])});
    if (op == "SPHERE" && parts.size() == 3)
        return create(Sphere{spatialPoint(parts[1]), number(parts[2])});
    if (op == "SCALE3D")
    {
        if (selection.size() != 1 || parts.size() != 2)
            throw std::invalid_argument("先选一个三维实体，再输入 SCALE3D 比例 或 SCALE3D sx,sy,sz");
        const auto value = parts[1];
        if (value.contains(',') && value.count(',') != 2)
            throw std::invalid_argument("分别缩放需要提供 X、Y、Z 三个比例");
        Vector3d k;
        if (value.contains(','))
        {
            const auto p = spatialPoint(value);
            k = {p.x, p.y, p.z};
        }
        else
            k.x = k.y = k.z = number(value);
        validateScale(k);
        return ScaleSolid{*selection.begin(), k};
    }
    if (op == "ROTATE3D")
    {
        if (selection.size() != 1 || parts.size() != 4)
            throw std::invalid_argument("先选一个三维实体，再输入 ROTATE3D 轴起点 轴终点 角度");
        const auto a = spatialPoint(parts[1]), b = spatialPoint(parts[2]);
        const auto degrees = number(parts[3]);
        rotationAxis(a, b, degrees);
        return RotateSolid{*selection.begin(), a, b, degrees};
    }
    if (op == "EXTRUDE")
    {
        if (selection.size() != 1 || parts.size() != 2)
            throw std::invalid_argument("先选一个圆或闭合多段线，再输入 EXTRUDE 高度");
        const auto h = number(parts[1]);
        validateExtrusion(h);
        return ExtrudeProfile{*selection.begin(), h, layer};
    }
    if (op == "UNION" || op == "SUBTRACT" || op == "INTERSECT")
    {
        // 选集按句柄排序，不含拾取顺序。差集必须由调用者明确指定主体。
        // 从命令参数中读取非零十六进制实体句柄。
        // 参数 index 为句柄在命令分词结果中的索引。
        auto handle = [&](int index)
        {
            bool ok = false;
            Handle value = parts.value(index).toULongLong(&ok, 16);
            if (!ok || !value || parts[index].startsWith('-'))
                throw std::invalid_argument("请依次指定主体、工具体的十六进制句柄");
            return value;
        };
        if (parts.size() != 3)
            throw std::invalid_argument("请依次输入主体和工具体句柄，例如 SUBTRACT A1 B2");
        const auto target = handle(1), tool = handle(2);
        if (target == tool)
            throw std::invalid_argument("主体和工具体必须不同");
        using Kind = BooleanKind;
        return CombineSolids{target, tool, op == "UNION" ? Kind::Unite : op == "INTERSECT" ? Kind::Intersect : Kind::Subtract};
    }
    if (op == "BOX" || op == "CYLINDER" || op == "SPHERE")
        throw std::invalid_argument("用法 BOX x,y,z 长 宽 高，CYLINDER x,y,z 半径 高，SPHERE x,y,z 半径");
    return {};
}
} // namespace agentcad::input
