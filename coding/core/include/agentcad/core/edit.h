#pragma once
#include <agentcad/core/model_snapshot.h>
#include <optional>
#include <vector>

namespace agentcad
{
// 编辑请求只保存值和文档内标识。命令、录制与 Python 共用此契约，无需包含 OCCT 头文件。
struct CreateLayer
{
    std::wstring name;
};

enum class LayerFlag
{
    Locked,
    Off
};

struct SetLayerFlag
{
    std::wstring name;
    LayerFlag flag;
    bool value;
};

struct AddLine
{
    Line line;
    std::wstring layer;
};

struct AddCircle
{
    Circle circle;
    std::wstring layer;
};

struct AddArc
{
    Arc arc;
    std::wstring layer;
};

struct AddPolyline
{
    Polyline path;
    std::wstring layer;
};

struct AddSolid
{
    Primitive shape;
    std::wstring layer;
};

struct ExtrudeProfile
{
    Handle profile;
    double height;
    std::wstring layer;
};

enum class BooleanKind
{
    Unite,
    Subtract,
    Intersect
};

struct RotateSolid
{
    Handle handle;
    Point3d first, second;
    double degrees;
};

// 沿世界坐标轴缩放，基点取执行时实体包围盒中心。回放不依赖原始绝对位置。
struct ScaleSolid
{
    Handle handle;
    Vector3d factors;
};

struct CombineSolids
{
    Handle target, tool;
    BooleanKind kind;
};

struct ChangeLayer
{
    Handle handle;
    std::wstring layer;
};

struct SetGeometry
{
    Handle handle;
    std::variant<Line, Circle> geometry;
};

enum class GeometryField
{
    Start,
    End,
    Center,
    Radius
};
using FieldValue = std::variant<Point3d, double>;

struct MoveEntity
{
    Handle handle;
    Vector3d delta;
};

struct MirrorEntity
{
    Handle handle;
    Point3d first, second;
};

struct CopyEntity
{
    Handle handle;
    Vector3d delta;
    Point3d base{};
    double degrees = 0;
};

struct RotateEntity
{
    Handle handle;
    Point3d base;
    double degrees;
};

struct OffsetEntity
{
    Handle handle;
    double distance;
    std::optional<Point3d> side;
};

struct TrimEntity
{
    Handle handle;
    std::vector<Handle> cutters;
    Point3d pick;
};

struct EraseEntity
{
    Handle handle;
};

struct AddText
{
    TextLabel text;
    std::wstring layer;
};

struct SetText
{
    Handle handle;
    std::wstring content;
    double height, rotation;
};

struct AddDimension
{
    Dimension dimension;
    std::wstring layer;
};

struct DefineBlock
{
    std::wstring name;
    Point3d base;
    std::vector<Handle> members;
};

struct InsertBlock
{
    std::wstring name;
    Point3d position;
    double scale = 1, rotation = 0;
    std::wstring layer;
};

struct RenameBlock
{
    std::wstring name, newName;
};

struct DeleteBlock
{
    std::wstring name;
};

using Edit = std::variant<CreateLayer, AddLine, AddCircle, AddArc, AddPolyline, ChangeLayer, MoveEntity, CopyEntity, RotateEntity, OffsetEntity,
                          TrimEntity, EraseEntity, SetLayerFlag, SetGeometry, AddText, SetText, AddDimension, DefineBlock, InsertBlock, RenameBlock,
                          DeleteBlock, MirrorEntity, AddSolid, ExtrudeProfile, CombineSolids, RotateSolid, ScaleSolid>;
} // namespace agentcad
