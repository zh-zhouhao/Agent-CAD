#pragma once
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <pythonoda/core/model_snapshot.h>
#include <pythonoda/oda/runtime.h>
#include <vector>

namespace pythonoda::oda
{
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
                          DeleteBlock, MirrorEntity, AddSolid, ExtrudeProfile, CombineSolids, RotateSolid>;

class Drawing final
{
public:
    static std::unique_ptr<Drawing> create(Runtime &runtime);
    static std::unique_ptr<Drawing> open(Runtime &runtime, const std::filesystem::path &path);

    static std::unique_ptr<Drawing> recover(Runtime &runtime, const std::filesystem::path &snapshot);

    Drawing(const Drawing &) = delete;
    Drawing &operator=(const Drawing &) = delete;
    ~Drawing();

    [[nodiscard]] ModelSnapshot snapshot() const;
    // 只读检查真实体积干涉，不生成交集实体，不修改撤销记录。
    [[nodiscard]] bool interferes(Handle first, Handle second) const;
    // 每个批次最多形成一条撤销记录。任何一个操作失败都要回滚前面已完成的写入。
    std::vector<Handle> apply(const std::vector<Edit> &changes);
    // 返回偏移或修剪完成后的曲线几何，不分配句柄，也不创建数据库撤销记录。
    [[nodiscard]] std::vector<EntityInfo> previewCurve(const Edit &change) const;
    // 复合命令延迟到第一次写入才启动事务，返回是否有编辑。
    bool atomic(const std::function<void()> &body);
    bool undo();
    bool redo();
    // 只有本会话另存出来的工作图允许继续保存。外部打开的原件始终走新路径。
    std::filesystem::path path() const;
    bool hasWorkingFile() const;
    void saveAs(const std::filesystem::path &path);
    std::filesystem::path save();
    void saveCopy(const std::filesystem::path &path) const;

private:
    enum class Output
    {
        Copy,
        SaveAs,
        Save
    };
    std::filesystem::path publish(const std::filesystem::path &path, Output mode) const;
    friend class Viewport;
    struct Impl;
    explicit Drawing(std::unique_ptr<Impl> impl);
    std::shared_ptr<Impl> impl_;
};
} // namespace pythonoda::oda
