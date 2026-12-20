#include "bridge.h"
#include <Windows.h>
#include <filesystem>
#include <pybind11/embed.h>
#include <pybind11/stl.h>

namespace py = pybind11;

namespace pythonoda::scripts
{
namespace
{
// 只在本次宿主调用期间、当前 UI 线程上允许访问文档。其他线程拿不到上下文。
thread_local Context *active = nullptr;

Context &context()
{
    if (!active)
        throw std::logic_error("No active command on this thread");
    return *active;
}

py::tuple coordinates(Point3d point)
{
    return py::make_tuple(point.x, point.y, point.z);
}

Point3d point(const std::array<double, 3> &v)
{
    return {v[0], v[1], v[2]};
}

py::dict describe(Handle id)
{
    const auto &entity = context().model().entities.at(id);
    py::dict data;
    data["type"] = entity.type;
    data["layer"] = entity.layer;
    if (const auto *line = std::get_if<Line>(&entity.geometry))
    {
        data["type"] = "LINE";
        data["start"] = coordinates(line->start);
        data["end"] = coordinates(line->end);
        data["normal"] = py::make_tuple(line->normal.x, line->normal.y, line->normal.z);
    }
    if (const auto *circle = std::get_if<Circle>(&entity.geometry))
    {
        data["type"] = "CIRCLE";
        data["center"] = coordinates(circle->center);
        data["radius"] = circle->radius;
        data["normal"] = py::make_tuple(circle->normal.x, circle->normal.y, circle->normal.z);
    }
    return data;
}

PYBIND11_EMBEDDED_MODULE(_cad_native, m)
{
    m.def("name", [] { return context().name; });
    m.def("has_working_file", [] { return context().workingFile; });
    m.def("path", [] { return context().path; });
    m.def("selection", [] { return context().selection; });
    m.def("entity", &describe);
    m.def("handles",
          []
          {
              std::vector<Handle> out;
              for (const auto &entry : context().model().entities)
                  out.push_back(entry.first);
              return out;
          });
    m.def("layers",
          []
          {
              std::vector<std::wstring> out;
              for (const auto &entry : context().model().layers)
                  out.push_back(entry.first);
              return out;
          });
    m.def("layer_state",
          [](const std::wstring &name)
          {
              const auto &flags = context().model().layers.at(name);
              return py::make_tuple(flags.locked, !flags.off && !flags.frozen, flags.frozen);
          });
    m.def("set_layer",
          [](const std::wstring &name, bool lock, bool value)
          {
              const auto &flags = context().model().layers.at(name);
              if (!lock && flags.frozen)
                  throw std::invalid_argument("冻结图层不支持显隐编辑");
              if ((lock ? flags.locked : flags.off) == value)
                  return std::size_t{0};
              return context().edit({oda::SetLayerFlag{name, lock ? oda::LayerFlag::Locked : oda::LayerFlag::Off, value}}).size();
          });
    m.def("set_point",
          [](Handle id, const std::string &key, const std::array<double, 3> &coords)
          {
              using Field = oda::GeometryField;
              if (key != "start" && key != "end" && key != "center")
                  throw std::invalid_argument("未知坐标属性");
              return context().geometry({id}, key == "start" ? Field::Start : key == "end" ? Field::End : Field::Center, point(coords));
          });
    m.def("set_radius", [](const std::vector<Handle> &ids, double radius) { return context().geometry(ids, oda::GeometryField::Radius, radius); });
    m.def("ensure", [](const std::wstring &name) { context().edit({oda::CreateLayer{name}}); });
    m.def("line", [](const std::array<double, 3> &a, const std::array<double, 3> &b, const std::wstring &layer)
          { return context().edit({oda::AddLine{{point(a), point(b)}, layer}}).at(0); });
    m.def("circle", [](const std::array<double, 3> &c, double radius, const std::wstring &layer)
          { return context().edit({oda::AddCircle{{point(c), radius}, layer}}).at(0); });
    m.def("change",
          [](const std::vector<Handle> &ids, const std::wstring &layer)
          {
              std::vector<oda::Edit> batch;
              for (auto id : ids)
                  if (context().model().entities.at(id).layer != layer)
                      batch.push_back(oda::ChangeLayer{id, layer});
              return context().edit(batch).size();
          });
    m.def("move",
          [](const std::vector<Handle> &ids, const std::array<double, 3> &delta)
          {
              std::vector<oda::Edit> batch;
              if (delta[0] != 0 || delta[1] != 0 || delta[2] != 0)
                  for (auto id : ids)
                      batch.push_back(oda::MoveEntity{id, {delta[0], delta[1], delta[2]}});
              return context().edit(batch).size();
          });
    m.def("erase",
          [](const std::vector<Handle> &ids)
          {
              std::vector<oda::Edit> batch;
              for (auto id : ids)
                  batch.push_back(oda::EraseEntity{id});
              return context().edit(batch).size();
          });
    m.def("fit", [] { context().fit(); });
}

class Interpreter final : public Engine
{
public:
    Result run(const std::string &action, const std::wstring &argument, Context *host) override
    {
        Result result;
        if (active)
        {
            result.output = "Recursive command rejected";
            return result;
        }
        try
        {
            if (!python_)
            {
                PyConfig config;
                PyConfig_InitIsolatedConfig(&config);
                config.write_bytecode = 0;
                config.site_import = 0;
                config.install_signal_handlers = 0;
                auto status = PyConfig_SetString(&config, &config.home, PYTHONODA_PY_HOME);
                if (PyStatus_Exception(status))
                {
                    PyConfig_Clear(&config);
                    throw std::runtime_error("Python home unavailable");
                }
                python_ = std::make_unique<py::scoped_interpreter>(&config, 0, nullptr, false);
                released_ = std::make_unique<py::gil_scoped_release>();
            }
            py::gil_scoped_acquire gil;
            try
            {
                if (!loaded_)
                {
                    std::wstring path(32768, L'\0');
                    const auto count = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
                    if (count == 0 || count >= path.size())
                        throw std::runtime_error("Cannot locate host");
                    path.resize(count);
                    const auto root = std::filesystem::path(path).parent_path() / L"python";
                    py::module_::import("sys").attr("path").attr("insert")(0, root.wstring());
                    loaded_ = true;
                }
                active = host;
                auto module = py::module_::import("cad._host");
                auto response = module.attr("dispatch")(action, argument).cast<py::dict>();
                result.output = response["output"].cast<std::string>();
                for (auto item : response["plugins"].cast<py::list>())
                {
                    auto info = py::reinterpret_borrow<py::dict>(item);
                    result.plugins.push_back({info["id"].cast<std::wstring>(), info["name"].cast<std::wstring>(),
                                              info["version"].cast<std::wstring>(), info["path"].cast<std::wstring>(), info["enabled"].cast<bool>(),
                                              info["commands"].cast<std::vector<std::string>>()});
                }
                result.ok = true;
            }
            catch (const py::error_already_set &error)
            {
                result.output = error.what();
            }
        }
        catch (const std::exception &error)
        {
            result.output = error.what();
        }
        active = nullptr;
        return result;
    }

    void release() noexcept override
    {
        delete this;
    }

private:
    // 先归还 GIL，再析构解释器。任何 py::object 都不得在解释器之后析构。
    std::unique_ptr<py::scoped_interpreter> python_;
    std::unique_ptr<py::gil_scoped_release> released_;
    bool loaded_ = false;
};
} // namespace

extern "C" __declspec(dllexport) Engine *createCadPythonV2()
{
    return new Interpreter;
}
} // namespace pythonoda::scripts
