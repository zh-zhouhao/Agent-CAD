#pragma once
#include <agentcad/core/edit.h>
#include <agentcad/core/snap_index.h>
#include <functional>
#include <string>
#include <vector>

namespace agentcad::scripts
{
// 同构建、同 CRT 的内部模块接口。插件只能看到 Python 值和当前调用的短期代理。
struct Context
{
    std::wstring name;
    std::wstring path;
    // 选择集取自调用开始时，model 回调读取会话的当前快照，脚本内可看见同次调用已完成的编辑。
    std::vector<Handle> selection;
    std::function<const ModelSnapshot &()> model;
    std::function<std::vector<Handle>(const std::vector<Edit> &)> edit;
    std::function<void()> fit;
    std::function<std::size_t(const std::vector<Handle> &, GeometryField, const FieldValue &)> geometry;
    bool workingFile;
    std::function<void(const std::string &)> view;
    std::function<std::optional<SnapHit>(Point3d, double, std::optional<Point3d>)> nearest;
    std::function<bool(Handle, Handle)> interferes;
    std::function<SolidInspection(Handle)> inspectSolid;
    std::function<Clearance(Handle, Handle)> clearance;
};

struct Plugin
{
    std::wstring id, name, version, path;
    bool enabled;
    std::vector<std::string> commands;
};

struct Result
{
    bool ok = false;
    std::string output;
    std::vector<Plugin> plugins;
};

struct Engine
{
    /// 执行宿主动作，并返回执行状态、输出及插件列表。
    /// @param action 宿主分派的动作名称。
    /// @param argument 要传递的文本参数。
    /// @param context 当前图纸上下文，不访问图纸时可为空。
    virtual Result run(const std::string &action, const std::wstring &argument, Context *context) = 0;
    /// 在提供引擎实现的模块内销毁实例。
    virtual void release() noexcept = 0;

protected:
    /// 关闭通过 release 管理的引擎基类生命周期。
    ~Engine() = default;
};

// V10 增加实体检查与间距回调。跨 DLL 的数据布局变动必须同步更新工厂符号。
using CreateEngine = Engine *(*)(const std::wstring &packageRoot);
} // namespace agentcad::scripts
