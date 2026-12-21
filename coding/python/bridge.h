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
    std::vector<Handle> selection;
    std::function<const ModelSnapshot &()> model;
    std::function<std::vector<Handle>(const std::vector<Edit> &)> edit;
    std::function<void()> fit;
    std::function<std::size_t(const std::vector<Handle> &, GeometryField, const FieldValue &)> geometry;
    bool workingFile;
    std::function<void(const std::string &)> view;
    std::function<std::optional<SnapHit>(Point3d, double, std::optional<Point3d>)> nearest;
    std::function<bool(Handle, Handle)> interferes;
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
    virtual Result run(const std::string &action, const std::wstring &argument, Context *context) = 0;
    virtual void release() noexcept = 0;

protected:
    ~Engine() = default;
};

// V9 的 Edit 变体包含三维缩放操作。跨 DLL 的数据布局变动必须同步更新工厂符号。
using CreateEngine = Engine *(*)(const std::wstring &packageRoot);
} // namespace agentcad::scripts
