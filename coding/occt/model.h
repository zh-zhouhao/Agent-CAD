#pragma once
#include <QString>
#include <Standard_Failure.hxx>
#include <TopoDS_Shape.hxx>
#include <agentcad/occt/document.h>
#include <thread>

namespace agentcad::occt
{
// 原生形体与二维元数据一起进入历史版本。所有建模操作只生成新拓扑，旧版本与当前版本可安全共享未改动的 TShape。
struct Model
{
    ModelSnapshot data{4, L"0", {{L"0", {}}}};
    std::map<Handle, TopoDS_Shape> shapes;
    std::map<Handle, std::vector<EntityInfo>> definitions;
    std::map<std::wstring, Handle> layerIds{{L"0", 1}};

    /// 取出可见实体，并按需检查其图层可写。
    /// @param id 实体句柄。
    /// @param write 是否要求可写。
    const EntityInfo &get(Handle id, bool write = true) const;
    /// 校验对象类型后返回原生空间拓扑。
    /// @param id 三维实体句柄。
    /// @param write 是否要求可写。
    const TopoDS_Shape &solid(Handle id, bool write = true) const;
    /// 检查目标图层存在、可见且未锁定。
    /// @param layer 待写入图层名。
    void writable(const std::wstring &layer) const;
    /// 在当前暂存模型上执行编辑，维护快照、拓扑、块引用和句柄分配。
    /// @param changes 按顺序执行的编辑请求。
    /// @param next 下一个可分配的持久句柄，执行中推进。
    std::vector<Handle> edit(const std::vector<Edit> &changes, Handle &next);
    /// 求偏移结果或修剪后的保留段，不分配句柄。
    /// @param change 偏移或修剪请求。
    std::vector<EntityInfo> curves(const Edit &change) const;
};

/// 校验图层或块名称能否存入工程。
/// @param name 待检查的名称。
void validateName(const std::wstring &name);
/// 按实体的几何类型校验可保存及可编辑数据。
/// @param e 待校验的实体描述。
void validate(const EntityInfo &e);
/// 拒绝非有限或带高程的平面实体坐标。
/// @param p 待校验的坐标。
void checkPoint(Point3d p);
/// 测量原生形体的三维范围和体积，生成快照数据。
/// @param shape 待测 OCCT 形体。
SolidInfo measure(const TopoDS_Shape &shape);
/// 按原生拓扑积分并统计子形状，不使用显示网格或包围盒估计。
SolidInspection inspect(const TopoDS_Shape &shape);
/// 分别计算各封闭体之间的最小距离，包括布尔运算返回的复合形体。
Clearance minimumClearance(const TopoDS_Shape &a, const TopoDS_Shape &b);
/// 从基本实体描述创建原生 B-Rep。
/// @param shape 长方体、圆柱体或球体的参数。
TopoDS_Shape primitive(const Primitive &shape);
/// 由平面封闭轮廓生成沿 Z 方向的实体。
/// @param profile 待拉伸的轮廓实体。
/// @param height 有符号拉伸高度。
TopoDS_Shape extrude(const EntityInfo &profile, double height);
/// 按指定模式计算两个实体的布尔结果。
/// @param a 主实体。
/// @param b 另一实体，差集时为切除工具。
/// @param kind 并集、差集或交集模式。
TopoDS_Shape combine(const TopoDS_Shape &a, const TopoDS_Shape &b, BooleanKind kind);
/// 用布尔公共部分判断两个形体是否存在体积干涉。
/// @param a 第一形体。
/// @param b 第二形体。
bool overlap(const TopoDS_Shape &a, const TopoDS_Shape &b);
/// 以包围盒中心为基点沿世界轴缩放实体。
/// @param s 原实体拓扑。
/// @param bounds 原实体包围盒。
/// @param factors 三个世界轴的缩放倍率。
TopoDS_Shape scaleSolid(const TopoDS_Shape &s, const Bounds3d &bounds, Vector3d factors);
/// 绕两点定义的空间轴旋转实体。
/// @param s 原实体拓扑。
/// @param a 轴起点。
/// @param b 轴终点。
/// @param degrees 角度，单位为度。
TopoDS_Shape rotate(const TopoDS_Shape &s, Point3d a, Point3d b, double degrees);
/// 围绕过基点的 Z 轴旋转，再按空间向量平移实体。
/// @param s 原实体拓扑。
/// @param base 旋转基点。
/// @param degrees 角度，单位为度。
/// @param delta 随后应用的位移。
TopoDS_Shape transform(const TopoDS_Shape &s, Point3d base, double degrees, Vector3d delta);

/// 调用 OCCT 操作并把内核异常转换为业务异常。
/// @tparam F 可以无参数调用的内核操作类型。
/// @param body 待执行的内核回调。
template <class F> auto invoke(F &&body)
{
    try
    {
        return body();
    }
    catch (const Standard_Failure &failure)
    {
        const auto *why = failure.GetMessageString();
        throw std::runtime_error(std::string("OCCT 几何操作失败，") + (why ? why : "未知错误"));
    }
}

/// 验证文件头和内容后重建模型以及句柄分配位置。
/// @param path 工程输入文件路径。
/// @param next 接收下一可用句柄的输出参数。
Model readProject(const QString &path, Handle &next);
/// 把模型、下一句柄和数据校验信息写成工程文件。
/// @param path 目标暂存路径。
/// @param model 要序列化的模型。
/// @param next 下一个可分配的持久句柄。
void writeProject(const QString &path, const Model &model, Handle next);
/// 读取 STEP 并把其中定位后的实体展开成工程模型。
/// @param path STEP 来源路径。
/// @param next 下一个可分配句柄，导入中推进。
Model readStep(const QString &path, Handle &next);
/// 将工程中的实体拓扑写为 STEP 流。
/// @param path STEP 输出路径。
/// @param model 供导出的工程模型。
void writeStep(const QString &path, const Model &model);

// 发布后的场景不可变。多个视口可读取同一版本，文件句柄与历史只归文档所有。
struct Scene
{
    const std::thread::id owner = std::this_thread::get_id();
    std::shared_ptr<const Model> model = std::make_shared<Model>();

    /// 检查当前线程是否为场景的所属线程。
    void check() const
    {
        if (owner != std::this_thread::get_id())
            throw std::logic_error("请在文档所属线程操作模型");
    }
};
} // namespace agentcad::occt
