#pragma once
#include <functional>
#include <pythonoda/core/snap_index.h>
#include <pythonoda/oda/drawing.h>
#include <string>
#include <vector>

namespace pythonoda::scripts
{
// 同构建、同 CRT 的内部模块接口。插件只能看到 Python 值和当前调用的短期代理。
struct Context
{
    std::wstring name;
    std::wstring path;
    std::vector<Handle> selection;
    std::function<const ModelSnapshot &()> model;
    std::function<std::vector<Handle>(const std::vector<oda::Edit> &)> edit;
    std::function<void()> fit;
    std::function<std::size_t(const std::vector<Handle> &, oda::GeometryField, const oda::FieldValue &)> geometry;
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

// 创建成功即表示内置绑定和宿主调度入口均可用。
using CreateEngine = Engine *(*)(const std::wstring &packageRoot);
} // namespace pythonoda::scripts
