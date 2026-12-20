#include "bridge.h"
#include <cmath>
#include <memory>
#include <pybind11/embed.h>
#include <pybind11/stl.h>
#include <pythonoda/commands/drafting.h>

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
    data["type"] = entity.scriptType();
    data["layer"] = entity.layer;
    if (const auto *solid = std::get_if<SolidInfo>(&entity.geometry))
    {
        data["bounds3d"] = py::none();
        if (solid->extents)
            data["bounds3d"] = py::make_tuple(coordinates(solid->extents->minimum), coordinates(solid->extents->maximum));
        data["volume"] = py::cast(solid->volume);
    }
    if (const auto *line = std::get_if<Line>(&entity.geometry))
    {
        data["start"] = coordinates(line->start);
        data["end"] = coordinates(line->end);
        data["normal"] = py::make_tuple(line->normal.x, line->normal.y, line->normal.z);
    }
    if (const auto *circle = std::get_if<Circle>(&entity.geometry))
    {
        data["center"] = coordinates(circle->center);
        data["radius"] = circle->radius;
        data["normal"] = py::make_tuple(circle->normal.x, circle->normal.y, circle->normal.z);
    }
    if (const auto *arc = std::get_if<Arc>(&entity.geometry))
    {
        data["center"] = coordinates(arc->center);
        data["radius"] = arc->radius;
        data["start_angle"] = arc->start * 180 / pi;
        data["sweep_angle"] = arc->sweep * 180 / pi;
        data["normal"] = py::make_tuple(arc->normal.x, arc->normal.y, arc->normal.z);
        if (entity.planar())
        {
            data["start"] = coordinates(arcPoint(*arc, 0));
            data["end"] = coordinates(arcPoint(*arc, 1));
        }
    }
    if (const auto *path = std::get_if<Polyline>(&entity.geometry))
    {
        data["normal"] = py::make_tuple(path->normal.x, path->normal.y, path->normal.z);
        data["closed"] = path->closed;
        data["bulges"] = path->bulges;
        py::tuple vertices(path->points.size());
        for (std::size_t i = 0; i < path->points.size(); ++i)
            vertices[i] = coordinates(path->points[i]);
        data["points"] = vertices;
    }
    auto position = [&](Point3d p, Vector3d normal, double rotation)
    {
        data["position"] = coordinates(p);
        data["normal"] = py::make_tuple(normal.x, normal.y, normal.z);
        data["rotation"] = rotation * 180 / pi;
    };
    if (auto *t = std::get_if<TextLabel>(&entity.geometry))
    {
        position(t->position, t->normal, t->rotation);
        data["text"] = t->content;
        data["height"] = t->height;
    }
    if (auto *b = std::get_if<BlockInstance>(&entity.geometry))
    {
        position(b->position, b->normal, b->rotation);
        data["block_name"] = b->name;
        data["scale"] = py::make_tuple(b->scale.x, b->scale.y, b->scale.z);
    }
    if (auto *d = std::get_if<Dimension>(&entity.geometry))
    {
        if (entity.planar())
            data["measurement"] = d->measurement();
        data["dimension_kind"] = d->kind == DimensionKind::Aligned  ? "aligned"
                                 : d->kind == DimensionKind::Linear ? "linear"
                                 : d->kind == DimensionKind::Radius ? "radius"
                                                                    : "diameter";
        data["first"] = coordinates(d->first);
        data["second"] = coordinates(d->second);
        data["location"] = coordinates(d->location);
        data["rotation"] = d->rotation * 180 / pi;
    }
    data["planar"] = entity.planar();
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
    using XYZ = std::array<double, 3>;
    m.def("box", [](const XYZ &corner, double length, double width, double height, const std::wstring &layer)
          { return context().edit({oda::AddSolid{Box{point(corner), length, width, height}, layer}}).at(0); });
    m.def("cylinder", [](const XYZ &base, double radius, double height, const std::wstring &layer)
          { return context().edit({oda::AddSolid{Cylinder{point(base), radius, height}, layer}}).at(0); });
    m.def("sphere", [](const XYZ &center, double radius, const std::wstring &layer)
          { return context().edit({oda::AddSolid{Sphere{point(center), radius}, layer}}).at(0); });
    m.def("extrude", [](Handle profile, double height, const std::wstring &layer)
          { return context().edit({oda::ExtrudeProfile{profile, height, layer}}).at(0); });
    m.def("interferes", [](Handle first, Handle second) { return context().interferes(first, second); });
    m.def("combine",
          [](const std::string &name, Handle target, Handle tool)
          {
              using Kind = oda::BooleanKind;
              if (name != "UNION" && name != "SUBTRACT" && name != "INTERSECT")
                  throw std::invalid_argument("未知实体运算");
              const auto kind = name == "UNION" ? Kind::Unite : name == "INTERSECT" ? Kind::Intersect : Kind::Subtract;
              return context().edit({oda::CombineSolids{target, tool, kind}}).at(0);
          });
    m.def("rotate3d", [](Handle id, const XYZ &a, const XYZ &b, double angle)
          { return context().edit({oda::RotateSolid{id, point(a), point(b), angle}}).at(0); });
    m.def("view", [](const std::string &name) { context().view(name); });
    m.def("arc", [](const XYZ &a, const XYZ &b, const XYZ &c, const std::wstring &layer)
          { return context().edit({oda::AddArc{threePointArc(point(a), point(b), point(c)), layer}}).at(0); });
    m.def("rectangle", [](const XYZ &a, const XYZ &b, const std::wstring &layer)
          { return context().edit({oda::AddPolyline{rectangle(point(a), point(b)), layer}}).at(0); });
    m.def("polyline",
          [](const std::vector<XYZ> &vertices, bool closed, const std::wstring &layer)
          {
              Polyline path;
              path.closed = closed;
              path.points.reserve(vertices.size());
              for (const auto &vertex : vertices)
                  path.points.push_back(point(vertex));
              return context().edit({oda::AddPolyline{std::move(path), layer}}).at(0);
          });
    m.def("text", [](const XYZ &at, const std::wstring &content, double height, double angle, const std::wstring &layer)
          { return context().edit({oda::AddText{{point(at), content, height, angle * (pi / 180)}, layer}}).at(0); });
    m.def("set_text", [](Handle id, const std::wstring &content, double height, double angle)
          { return context().edit({oda::SetText{id, content, height, angle * (pi / 180)}}); });
    m.def("dimension",
          [](const std::string &kind, const XYZ &a, const XYZ &b, const XYZ &location, double angle, double leader, const std::wstring &layer)
          {
              Dimension d;
              d.first = point(a);
              d.second = point(b);
              d.location = point(location);
              if (kind == "linear")
              {
                  d.kind = DimensionKind::Linear;
                  d.rotation = angle * (pi / 180);
              }
              else if (kind == "radius" || kind == "diameter")
              {
                  d.kind = kind == "radius" ? DimensionKind::Radius : DimensionKind::Diameter;
                  d.leader = leader;
              }
              else if (kind != "aligned")
                  throw std::invalid_argument("标注类型无效");
              return context().edit({oda::AddDimension{d, layer}}).at(0);
          });
    m.def("blocks",
          []
          {
              py::dict blocks;
              for (const auto &[name, b] : context().model().blocks)
                  blocks[py::cast(name)] = py::make_tuple(b.references, b.attributes);
              return blocks;
          });
    m.def("define_block", [](const std::wstring &name, const XYZ &base, const drafting::Handles &ids)
          { context().edit({oda::DefineBlock{name, point(base), ids}}); });
    m.def("insert", [](const std::wstring &name, const XYZ &at, double scale, double angle, const std::wstring &layer)
          { return context().edit({oda::InsertBlock{name, point(at), scale, angle * (pi / 180), layer}}).at(0); });
    m.def("rename_block", [](const std::wstring &name, const std::wstring &next) { context().edit({oda::RenameBlock{name, next}}); });
    m.def("delete_block", [](const std::wstring &name) { context().edit({oda::DeleteBlock{name}}); });
    m.def("mirror",
          [](const drafting::Handles &ids, const XYZ &a, const XYZ &b) { return context().edit(drafting::mirror(ids, point(a), point(b))); });
    m.def("array_rect", [](const drafting::Handles &ids, int rows, int cols, double dx, double dy)
          { return context().edit(drafting::rectangular(ids, rows, cols, dx, dy)); });
    m.def("array_polar", [](const drafting::Handles &ids, const XYZ &base, int count, double degrees)
          { return context().edit(drafting::polar(ids, point(base), count, degrees)); });
    m.def("extend", [](Handle id, const drafting::Handles &edges, const XYZ &pick)
          { return context().edit(drafting::extend(context().model(), id, edges, point(pick))); });
    m.def("fillet", [](Handle a, const XYZ &pickA, Handle b, const XYZ &pickB, double r)
          { return context().edit(drafting::fillet(context().model(), a, point(pickA), b, point(pickB), r)); });
    m.def("copy",
          [](const std::vector<Handle> &ids, const XYZ &delta)
          {
              std::vector<oda::Edit> batch;
              if (delta[0] != 0 || delta[1] != 0 || delta[2] != 0)
                  for (auto id : ids)
                      batch.push_back(oda::CopyEntity{id, {delta[0], delta[1], delta[2]}});
              return context().edit(batch);
          });
    m.def("rotate",
          [](const std::vector<Handle> &ids, const XYZ &base, double angle)
          {
              std::vector<oda::Edit> batch;
              if (std::remainder(angle, 360.0) != 0)
                  for (auto id : ids)
                      batch.push_back(oda::RotateEntity{id, point(base), angle});
              return context().edit(batch);
          });
    m.def("offset",
          [](Handle id, double distance, std::optional<XYZ> side)
          {
              oda::OffsetEntity change{id, distance, {}};
              if (side)
                  change.side = point(*side);
              return context().edit({change});
          });
    m.def("trim",
          [](Handle id, const std::vector<Handle> &cutters, const XYZ &pick) { return context().edit({oda::TrimEntity{id, cutters, point(pick)}}); });
    m.def("orthogonal",
          [](const XYZ &base, const XYZ &cursor)
          {
              auto p = orthogonal(point(base), point(cursor));
              return py::make_tuple(p.x, p.y);
          });
    m.def("nearest",
          [](const XYZ &cursor, double tolerance, std::optional<XYZ> base) -> py::object
          {
              auto result = context().nearest(point(cursor), tolerance, base ? std::optional<Point3d>{point(*base)} : std::nullopt);
              if (!result)
                  return py::none();
              return py::make_tuple(result->name(), py::make_tuple(result->point.x, result->point.y));
          });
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
    explicit Interpreter(const std::wstring &packageRoot)
    {
        PyConfig config;
        PyConfig_InitIsolatedConfig(&config);
        config.write_bytecode = 0;
        config.site_import = 0;
        config.install_signal_handlers = 0;
        const auto status = PyConfig_SetString(&config, &config.home, PYTHONODA_PY_HOME);
        if (PyStatus_Exception(status))
        {
            PyConfig_Clear(&config);
            throw std::runtime_error("Python home unavailable");
        }
        python_ = std::make_unique<py::scoped_interpreter>(&config, 0, nullptr, false);
        try
        {
            // 只导入随宿主构建的 SDK。用户脚本和插件仍需显式选择。
            py::module_::import("sys").attr("path").attr("insert")(0, packageRoot);
            dispatch_ = py::module_::import("cad._host").attr("dispatch");
            if (!PyCallable_Check(dispatch_.ptr()))
                throw std::runtime_error("cad._host.dispatch is not callable");
        }
        catch (const py::error_already_set &error)
        {
            // 在 GIL 和解释器仍然有效时取出异常文本，避免 Python 引用跨越 DLL 生命周期。
            throw std::runtime_error(error.what());
        }
        released_ = std::make_unique<py::gil_scoped_release>();
    }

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
            py::gil_scoped_acquire gil;
            try
            {
                active = host;
                auto response = dispatch_(action, argument).cast<py::dict>();
                result.output = response["output"].cast<std::string>();
                for (auto item : response["plugins"].cast<py::list>())
                {
                    auto info = py::reinterpret_borrow<py::dict>(item);
                    result.plugins.push_back({info["id"].cast<std::wstring>(), info["name"].cast<std::wstring>(),
                                              info["version"].cast<std::wstring>(), info["path"].cast<std::wstring>(), info["enabled"].cast<bool>(),
                                              info["commands"].cast<std::vector<std::string>>()});
                }
                // 控制台的失败也携带先前输出和完整异常位置。失败标志必须到达事务边界。
                result.ok = response["ok"].cast<bool>();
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
    // 成员逆序析构：先重新取得 GIL，再释放调度函数，最后关闭解释器。
    std::unique_ptr<py::scoped_interpreter> python_;
    py::object dispatch_;
    std::unique_ptr<py::gil_scoped_release> released_;
};
} // namespace

extern "C" __declspec(dllexport) Engine *createCadPythonV7(const std::wstring &packageRoot)
{
    return new Interpreter(packageRoot);
}
} // namespace pythonoda::scripts
