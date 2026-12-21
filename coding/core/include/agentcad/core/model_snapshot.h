#pragma once

#include <cstdint>
#include <map>
#include <agentcad/core/spatial.h>
#include <optional>
#include <string>
#include <variant>

namespace agentcad
{
// Handle 只在一张图内标识对象。跨会话写入前还须检查文档身份，不能把它当成全局 ID。
using Handle = std::uint64_t;

// 属性面板、校验诊断统一使用大写十六进制句柄，保留完整的 64 位标识。
/// 将完整对象句柄格式化为大写十六进制。
/// @param handle 文档内的 64 位句柄。
[[nodiscard]] std::string formatHandle(Handle handle);

struct LayerInfo
{
    bool locked = false;
    bool off = false;
    bool frozen = false;
};

// 角度统一用弧度。文字和块保留原始法向与比例，外部三维对象不投影为平面对象。
struct TextLabel
{
    Point3d position;
    std::wstring content;
    double height = 0, rotation = 0;
    Vector3d normal{0, 0, 1};
};

enum class DimensionKind
{
    Aligned,
    Linear,
    Radius,
    Diameter
};

struct Dimension
{
    DimensionKind kind = DimensionKind::Aligned;
    // 线性尺寸为两个尺寸界线原点和尺寸线位置。圆尺寸为圆心、弦点和引线长度。
    Point3d first, second, location;
    double rotation = 0, leader = 0;
    Vector3d normal{0, 0, 1};
    /// 返回标注显示的线性距离、半径或直径。
    double measurement() const;
};

struct BlockInstance
{
    std::wstring name;
    Point3d position;
    Vector3d scale{1, 1, 1};
    double rotation = 0;
    Vector3d normal{0, 0, 1};
};

struct BlockInfo
{
    Handle handle = 0;
    Point3d origin;
    int references = 0;
    bool attributes = false;
};

// 体积和范围由 OCCT 测量。未提供的测量值不能解释为零。
struct SolidInfo
{
    std::optional<Bounds3d> extents;
    std::optional<double> volume;
};

struct EntityInfo
{
    std::wstring layer;
    std::variant<std::monostate, Line, Circle, Arc, Polyline, TextLabel, Dimension, BlockInstance, SolidInfo> geometry;
    double thickness = 0;
    bool visible = true;
    /// 判断实体是否符合当前二维制图的几何约定。
    bool planar() const;
    // 从几何变体推导统一名称，修剪将圆变成圆弧时，面板和 Python 会同时看到新类型。
    /// 根据几何变体返回命令和脚本使用的实体类型名。
    [[nodiscard]] std::wstring type() const;
};

// 供命令、属性面板和 Python 读取的值快照。实体拓扑和块定义保存在 OCCT 文档中。
struct ModelSnapshot
{
    int insertionUnits = 0;
    std::wstring currentLayer;
    std::map<std::wstring, LayerInfo> layers;
    std::map<Handle, EntityInfo> entities;
    std::map<std::wstring, BlockInfo> blocks;

    // 视口选集、捕捉与绘制预览共用同一可见性规则。锁定层仍允许查看和捕捉。
    /// 判断对象和所属图层是否允许视口查询。
    /// @param handle 待查实体句柄。
    bool visible(Handle handle) const;
};

// 按持久句柄比较，允许遍历次序变化。返回空串表示已采集的属性一致。
/// 比较快照的持久对象和属性，返回首个不一致的诊断。
/// @param expected 预期快照。
/// @param actual 实际快照。
[[nodiscard]] std::string firstDifference(const ModelSnapshot &expected, const ModelSnapshot &actual);
} // namespace agentcad
