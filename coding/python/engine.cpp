#include "bridge.h"
#include <agentcad/commands/drafting.h>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <pybind11/embed.h>
#include <pybind11/stl.h>
#include <string>

namespace py = pybind11;

namespace agentcad::scripts
{
namespace
{
// 只在本次宿主调用期间、当前 UI 线程上允许访问文档。其他线程拿不到上下文。
thread_local Context *active = nullptr;

/// 取得本次脚本调用绑定的文档上下文，缺失时拒绝访问。
Context &context()
{
    if (!active)
        throw std::logic_error("No active command on this thread");
    return *active;
}

/// 将模型点转换成 Python 可读的三元坐标。
/// @param point 要转换的模型点。
py::tuple coordinates(Point3d point)
{
    return py::make_tuple(point.x, point.y, point.z);
}

/// 把 Python 转换得到的三轴数值组合成模型点。
/// @param v 按 X、Y、Z 排列的数值。
Point3d point(const std::array<double, 3> &v)
{
    return {v[0], v[1], v[2]};
}

/// 把模型快照中的指定实体描述转换为 Python 字典。
/// @param id 文档内实体句柄。
py::dict describe(Handle id)
{
    const auto &entity = context().model().entities.at(id);
    py::dict data;
    data["type"] = entity.type();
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
    // 把图元位置、法向和旋转写入 Python 字典，旋转转换为角度。
    // 参数 p 为图元位置，normal 为图元平面法向，rotation 为内部使用的弧度旋转角。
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

// SDK 的底层模块。把 Python 参数转成 Edit 等值类型，再由宿主回调访问当前图纸。
/// 向嵌入式 SDK 注册原生类型和调用入口。
/// @param _cad_native 注册的 Python 模块名。
/// @param m 用来添加绑定的模块对象。
PYBIND11_EMBEDDED_MODULE(_cad_native, m)
{
    // 返回当前脚本操作的图纸名称。
    m.def("name", [] { return context().name; });
    // 返回当前图纸是否已有原生工作文件。
    m.def("has_working_file", [] { return context().workingFile; });
    // 返回当前脚本上下文中的图纸路径。
    m.def("path", [] { return context().path; });
    // 返回脚本启动时捕获的选集句柄。
    m.def("selection", [] { return context().selection; });
    m.def("entity", &describe);
    m.def("handles",
          // 列出事务当前模型中的全部实体句柄。
          []
          {
              std::vector<Handle> out;
              for (const auto &entry : context().model().entities)
                  out.push_back(entry.first);
              return out;
          });
    m.def("layers",
          // 列出事务当前模型中的全部图层名。
          []
          {
              std::vector<std::wstring> out;
              for (const auto &entry : context().model().layers)
                  out.push_back(entry.first);
              return out;
          });
    m.def("layer_state",
          // 查询图层的锁定、可见和冻结状态。
          // 参数 name 为待查询的图层名。
          [](const std::wstring &name)
          {
              const auto &flags = context().model().layers.at(name);
              return py::make_tuple(flags.locked, !flags.off && !flags.frozen, flags.frozen);
          });
    m.def("set_layer",
          // 修改图层的锁定或关闭标志，状态相同时返回零。
          // 参数 name 为待修改的图层名，lock 为是否操作锁定标志，否则操作关闭标志，
          // value 为要设置的标志值。
          [](const std::wstring &name, bool lock, bool value)
          {
              const auto &flags = context().model().layers.at(name);
              if (!lock && flags.frozen)
                  throw std::invalid_argument("冻结图层不支持显隐编辑");
              if ((lock ? flags.locked : flags.off) == value)
                  return std::size_t{0};
              return context().edit({SetLayerFlag{name, lock ? LayerFlag::Locked : LayerFlag::Off, value}}).size();
          });
    m.def("set_point",
          // 按字段名更新实体的一个坐标属性。
          // 参数 id 为实体句柄，key 为坐标字段名 start、end 或 center，coords 为新的坐标序列。
          [](Handle id, const std::string &key, const std::array<double, 3> &coords)
          {
              using Field = GeometryField;
              if (key != "start" && key != "end" && key != "center")
                  throw std::invalid_argument("未知坐标属性");
              return context().geometry({id}, key == "start" ? Field::Start : key == "end" ? Field::End : Field::Center, point(coords));
          });
    // 批量修改圆半径，几何校验由文档会话执行。
    // 参数 ids 为目标实体句柄列表，radius 为新半径。
    m.def("set_radius", [](const std::vector<Handle> &ids, double radius) { return context().geometry(ids, GeometryField::Radius, radius); });
    // 把创建图层的请求提交给脚本宿主。
    // 参数 name 为拟创建的图层名。
    m.def("ensure", [](const std::wstring &name) { context().edit({CreateLayer{name}}); });
    // 把 Python 坐标转换成绘图端点，创建直线并返回句柄。
    // 参数 a 为直线起点坐标，b 为直线终点坐标，layer 为目标图层。
    m.def("line", [](const std::array<double, 3> &a, const std::array<double, 3> &b, const std::wstring &layer)
          { return context().edit({AddLine{{point(a), point(b)}, layer}}).at(0); });
    // 创建圆并返回句柄。
    // 参数 c 为圆心坐标，radius 为圆半径，layer 为目标图层。
    m.def("circle", [](const std::array<double, 3> &c, double radius, const std::wstring &layer)
          { return context().edit({AddCircle{{point(c), radius}, layer}}).at(0); });
    using XYZ = std::array<double, 3>;
    // 创建轴对齐的长方体并返回句柄。
    // 参数 corner 为长方体的起始角点，length 为X 方向尺寸，width 为Y 方向尺寸，
    // height 为Z 方向尺寸，layer 为目标图层。
    m.def("box", [](const XYZ &corner, double length, double width, double height, const std::wstring &layer)
          { return context().edit({AddSolid{Box{point(corner), length, width, height}, layer}}).at(0); });
    // 创建沿 Z 轴的圆柱并返回句柄。
    // 参数 base 为底面中心坐标，radius 为底面半径，height 为圆柱高度，layer 为目标图层。
    m.def("cylinder", [](const XYZ &base, double radius, double height, const std::wstring &layer)
          { return context().edit({AddSolid{Cylinder{point(base), radius, height}, layer}}).at(0); });
    // 创建球体并返回句柄。
    // 参数 center 为球心坐标，radius 为球半径，layer 为目标图层。
    m.def("sphere", [](const XYZ &center, double radius, const std::wstring &layer)
          { return context().edit({AddSolid{Sphere{point(center), radius}, layer}}).at(0); });
    m.def("extrude",
          // 用已有的平面轮廓拉伸出实体并返回句柄。
          // 参数 profile 为平面轮廓句柄，height 为沿 Z 方向的拉伸高度，layer 为目标图层。
          [](Handle profile, double height, const std::wstring &layer) { return context().edit({ExtrudeProfile{profile, height, layer}}).at(0); });
    // 检查两个三维实体是否干涉。
    // 参数 first 为第一个实体句柄，second 为第二个实体句柄。
    m.def("interferes", [](Handle first, Handle second) { return context().interferes(first, second); });
    // 只把值快照交给脚本。脚本可以保留报告，不能跨命令持有内核拓扑。
    m.def("inspect_solid",
          [](Handle id)
          {
              const auto info = context().inspectSolid(id);
              py::dict data;
              data["valid"] = info.valid;
              data["solids"] = info.solids;
              data["faces"] = info.faces;
              data["edges"] = info.edges;
              data["vertices"] = info.vertices;
              data["area"] = info.area;
              data["volume"] = info.volume;
              data["centroid"] = coordinates(info.centroid);
              return data;
          });
    m.def("clearance",
          [](Handle first, Handle second)
          {
              const auto result = context().clearance(first, second);
              py::dict data;
              data["distance"] = result.distance;
              data["first"] = coordinates(result.first);
              data["second"] = coordinates(result.second);
              return data;
          });
    m.def("combine",
          // 解析 Python 的布尔运算名，提交两个实体间的运算。
          // 参数 name 为布尔运算名称，target 为主体句柄，tool 为工具体句柄。
          [](const std::string &name, Handle target, Handle tool)
          {
              using Kind = BooleanKind;
              if (name != "UNION" && name != "SUBTRACT" && name != "INTERSECT")
                  throw std::invalid_argument("未知实体运算");
              const auto kind = name == "UNION" ? Kind::Unite : name == "INTERSECT" ? Kind::Intersect : Kind::Subtract;
              return context().edit({CombineSolids{target, tool, kind}}).at(0);
          });
    // 按三个坐标轴的比例缩放实体。
    // 参数 id 为待缩放的实体句柄，k 为沿 X、Y、Z 的比例。
    m.def("scale3d", [](Handle id, const XYZ &k) { return context().edit({ScaleSolid{id, {k[0], k[1], k[2]}}}).at(0); });
    m.def("rotate3d",
          // 绕两个点确定的空间轴旋转实体。
          // 参数 id 为待旋转的实体句柄，a 为旋转轴起点坐标，b 为旋转轴终点坐标，
          // angle 为旋转角度，单位为度。
          [](Handle id, const XYZ &a, const XYZ &b, double angle) { return context().edit({RotateSolid{id, point(a), point(b), angle}}).at(0); });
    // 把标准视图切换请求交给宿主。
    // 参数 name 为标准视图名称。
    m.def("view", [](const std::string &name) { context().view(name); });
    // 从顺序排列的三个点建立圆弧并返回句柄。
    // 参数 a 为圆弧起点，b 为圆弧经过点，c 为圆弧终点，layer 为目标图层。
    m.def("arc", [](const XYZ &a, const XYZ &b, const XYZ &c, const std::wstring &layer)
          { return context().edit({AddArc{threePointArc(point(a), point(b), point(c)), layer}}).at(0); });
    // 用两个对角点建立矩形多段线并返回句柄。
    // 参数 a 为第一个对角点，b 为第二个对角点，layer 为目标图层。
    m.def("rectangle", [](const XYZ &a, const XYZ &b, const std::wstring &layer)
          { return context().edit({AddPolyline{rectangle(point(a), point(b)), layer}}).at(0); });
    m.def("polyline",
          // 将 Python 顶点序列转换成可开可闭的多段线。
          // 参数 vertices 为按顺序排列的坐标序列，closed 为是否闭合多段线，layer 为目标图层。
          [](const std::vector<XYZ> &vertices, bool closed, const std::wstring &layer)
          {
              Polyline path;
              path.closed = closed;
              path.points.reserve(vertices.size());
              for (const auto &vertex : vertices)
                  path.points.push_back(point(vertex));
              return context().edit({AddPolyline{std::move(path), layer}}).at(0);
          });
    // 创建单行文字，旋转角由度转换为弧度。
    // 参数 at 为文字插入点，content 为文字内容，height 为模型空间字高，
    // angle 为旋转角度，单位为度，layer 为目标图层。
    m.def("text", [](const XYZ &at, const std::wstring &content, double height, double angle, const std::wstring &layer)
          { return context().edit({AddText{{point(at), content, height, angle * (pi / 180)}, layer}}).at(0); });
    // 修改已有文字的内容、字高和旋转角。
    // 参数 id 为文字实体句柄，content 为新文字内容，height 为新的模型空间字高，
    // angle 为新的旋转角度，单位为度。
    m.def("set_text", [](Handle id, const std::wstring &content, double height, double angle)
          { return context().edit({SetText{id, content, height, angle * (pi / 180)}}); });
    m.def("dimension",
          // 组装指定类型的标注并通过宿主写入图纸。
          // 参数 kind 为标注类型，a 为第一个测量点，对径向标注为圆心，
          // b 为第二个测量点，对径向标注为圆周点，location 为标注放置坐标，
          // angle 为线性标注的旋转角度，单位为度，leader 为径向标注是否绘制引线，
          // layer 为目标图层。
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
              return context().edit({AddDimension{d, layer}}).at(0);
          });
    m.def("blocks",
          // 读取全部块定义，按名返回其引用数和属性标志。
          []
          {
              py::dict blocks;
              for (const auto &[name, b] : context().model().blocks)
                  blocks[py::cast(name)] = py::make_tuple(b.references, b.attributes);
              return blocks;
          });
    m.def("define_block",
          // 用现有图元定义可重复插入的块。
          // 参数 name 为块名称，base 为块定义的基点坐标，ids 为用于定义块的实体句柄列表。
          [](const std::wstring &name, const XYZ &base, const drafting::Handles &ids) { context().edit({DefineBlock{name, point(base), ids}}); });
    // 以指定位置、缩放和旋转插入块实例。
    // 参数 name 为块定义名称，at 为插入点坐标，scale 为统一缩放倍率，angle 为旋转角度，单位为度，
    // layer 为目标图层。
    m.def("insert", [](const std::wstring &name, const XYZ &at, double scale, double angle, const std::wstring &layer)
          { return context().edit({InsertBlock{name, point(at), scale, angle * (pi / 180), layer}}).at(0); });
    // 通过宿主重命名块定义。
    // 参数 name 为原块名，next 为新块名。
    m.def("rename_block", [](const std::wstring &name, const std::wstring &next) { context().edit({RenameBlock{name, next}}); });
    // 提交删除块定义的请求，文档层检查引用状态。
    // 参数 name 为要删除的块名称。
    m.def("delete_block", [](const std::wstring &name) { context().edit({DeleteBlock{name}}); });
    m.def("mirror",
          // 按两点确定的轴镜像指定实体。
          // 参数 ids 为目标实体句柄列表，a 为镜像轴第一点，b 为镜像轴第二点。
          [](const drafting::Handles &ids, const XYZ &a, const XYZ &b) { return context().edit(drafting::mirror(ids, point(a), point(b))); });
    // 生成并提交矩形阵列的编辑批次。
    // 参数 ids 为源实体句柄列表，rows 为阵列行数，cols 为阵列列数，dx 为相邻列的 X 偏移，
    // dy 为相邻行的 Y 偏移。
    m.def("array_rect", [](const drafting::Handles &ids, int rows, int cols, double dx, double dy)
          { return context().edit(drafting::rectangular(ids, rows, cols, dx, dy)); });
    // 生成并提交环形阵列的编辑批次。
    // 参数 ids 为源实体句柄列表，base 为环形阵列的中心点，count 为阵列中的项目数，
    // degrees 为从原件起算的总扫角，单位为度。
    m.def("array_polar", [](const drafting::Handles &ids, const XYZ &base, int count, double degrees)
          { return context().edit(drafting::polar(ids, point(base), count, degrees)); });
    // 从当前事务的模型计算延伸结果并应用编辑。
    // 参数 id 为待延伸对象的句柄，edges 为可用作边界的实体句柄列表，
    // pick 为用来选择延伸侧的点击点。
    m.def("extend", [](Handle id, const drafting::Handles &edges, const XYZ &pick)
          { return context().edit(drafting::extend(context().model(), id, edges, point(pick))); });
    // 计算两线间的圆角，并在一个批次应用裁剪和圆弧。
    // 参数 a 为第一条线的句柄，pickA 为第一条线要保留的一侧，b 为第二条线的句柄，
    // pickB 为第二条线要保留的一侧，r 为圆角半径。
    m.def("fillet", [](Handle a, const XYZ &pickA, Handle b, const XYZ &pickB, double r)
          { return context().edit(drafting::fillet(context().model(), a, point(pickA), b, point(pickB), r)); });
    m.def("copy",
          // 按指定向量批量复制实体，零位移时提交空批次。
          // 参数 ids 为待复制的实体句柄列表，delta 为三轴位移。
          [](const std::vector<Handle> &ids, const XYZ &delta)
          {
              std::vector<Edit> batch;
              if (delta[0] != 0 || delta[1] != 0 || delta[2] != 0)
                  for (auto id : ids)
                      batch.push_back(CopyEntity{id, {delta[0], delta[1], delta[2]}});
              return context().edit(batch);
          });
    m.def("rotate",
          // 围绕平面基点批量旋转实体，整周旋转时提交空批次。
          // 参数 ids 为待旋转的实体句柄列表，base 为旋转基点坐标，angle 为旋转角度，单位为度。
          [](const std::vector<Handle> &ids, const XYZ &base, double angle)
          {
              std::vector<Edit> batch;
              if (std::remainder(angle, 360.0) != 0)
                  for (auto id : ids)
                      batch.push_back(RotateEntity{id, point(base), angle});
              return context().edit(batch);
          });
    m.def("offset",
          // 把偏移距离和可选选侧点提交给文档。
          // 参数 id 为待偏移对象的句柄，distance 为偏移距离，side 为可选的偏移侧坐标。
          [](Handle id, double distance, std::optional<XYZ> side)
          {
              OffsetEntity change{id, distance, {}};
              if (side)
                  change.side = point(*side);
              return context().edit({change});
          });
    m.def("trim",
          // 指定剪切边界和点选位置，删除目标上的被选区段。
          // 参数 id 为待修剪对象的句柄，cutters 为修剪边界的句柄列表，
          // pick 为用于定位被修剪区段的点击坐标。
          [](Handle id, const std::vector<Handle> &cutters, const XYZ &pick) { return context().edit({TrimEntity{id, cutters, point(pick)}}); });
    m.def("orthogonal",
          // 把指针点约束到过基点的最近水平或垂直方向。
          // 参数 base 为约束的基点坐标，cursor 为指针坐标。
          [](const XYZ &base, const XYZ &cursor)
          {
              auto p = orthogonal(point(base), point(cursor));
              return py::make_tuple(p.x, p.y);
          });
    m.def("nearest",
          // 在给定模型公差内查询捕捉点，命中时返回类型和坐标。
          // 参数 cursor 为指针坐标，tolerance 为模型空间捕捉公差，
          // base 为垂足或切点计算用的可选基点。
          [](const XYZ &cursor, double tolerance, std::optional<XYZ> base) -> py::object
          {
              auto result = context().nearest(point(cursor), tolerance, base ? std::optional<Point3d>{point(*base)} : std::nullopt);
              if (!result)
                  return py::none();
              return py::make_tuple(result->name(), py::make_tuple(result->point.x, result->point.y));
          });
    m.def("change",
          // 将不在目标图层的实体加入改层批次，返回提交条数。
          // 参数 ids 为要改层的实体句柄列表，layer 为目标图层名。
          [](const std::vector<Handle> &ids, const std::wstring &layer)
          {
              std::vector<Edit> batch;
              for (auto id : ids)
                  if (context().model().entities.at(id).layer != layer)
                      batch.push_back(ChangeLayer{id, layer});
              return context().edit(batch).size();
          });
    m.def("move",
          // 按位移批量移动实体，返回提交条数。
          // 参数 ids 为要移动的实体句柄列表，delta 为三轴位移。
          [](const std::vector<Handle> &ids, const std::array<double, 3> &delta)
          {
              std::vector<Edit> batch;
              if (delta[0] != 0 || delta[1] != 0 || delta[2] != 0)
                  for (auto id : ids)
                      batch.push_back(MoveEntity{id, {delta[0], delta[1], delta[2]}});
              return context().edit(batch).size();
          });
    m.def("erase",
          // 批量删除实体并返回提交条数。
          // 参数 ids 为要删除的实体句柄列表。
          [](const std::vector<Handle> &ids)
          {
              std::vector<Edit> batch;
              for (auto id : ids)
                  batch.push_back(EraseEntity{id});
              return context().edit(batch).size();
          });
    // 在脚本上下文登记全图视图请求。
    m.def("fit", [] { context().fit(); });
}

class Interpreter final : public Engine
{
public:
    /// 初始化隔离的解释器并装载宿主 SDK 的调度函数。
    /// @param packageRoot 宿主随附的 cad 包所在目录。
    explicit Interpreter(const std::wstring &packageRoot)
    {
        PyConfig config;
        PyConfig_InitIsolatedConfig(&config);
        config.write_bytecode = 0;
        config.site_import = 0;
        config.install_signal_handlers = 0;
        const auto status = PyConfig_SetString(&config, &config.home, AGENTCAD_PY_HOME);
        if (PyStatus_Exception(status))
        {
            PyConfig_Clear(&config);
            throw std::runtime_error("Python home unavailable");
        }
        python_ = std::make_unique<py::scoped_interpreter>(&config, 0, nullptr, false);
        try
        {
            // 只导入随宿主构建的 SDK。用户脚本和插件仍需显式选择。
            auto sys = py::module_::import("sys");
            sys.attr("path").attr("insert")(0, packageRoot);
            dispatch_ = py::module_::import("cad._host").attr("dispatch");
            if (!PyCallable_Check(dispatch_.ptr()))
                throw std::runtime_error("cad._host.dispatch is not callable");

            // 嵌入式解释器没有独立的 python.exe。需要调试 Python 时，先把 debugpy
            // 所在目录显式加入 sys.path，再由 VS Code 的 debugpy 配置连接当前进程。
            const char *debugEnabled = std::getenv("AGENTCAD_PY_DEBUG");
            if (debugEnabled && std::string(debugEnabled) == "1")
            {
                const char *debugpyPath = std::getenv("AGENTCAD_PY_DEBUGPY_PATH");
                if (!debugpyPath || *debugpyPath == '\0')
                    throw std::runtime_error("AGENTCAD_PY_DEBUGPY_PATH is required when AGENTCAD_PY_DEBUG=1");
                sys.attr("path").attr("insert")(0, debugpyPath);

                int port = 5678;
                if (const char *portText = std::getenv("AGENTCAD_PY_DEBUG_PORT"); portText && *portText)
                    port = std::stoi(portText);
                if (port < 1 || port > 65535)
                    throw std::runtime_error("AGENTCAD_PY_DEBUG_PORT must be between 1 and 65535");

                auto debugpy = py::module_::import("debugpy");
                // debugpy 默认用 sys.executable 启动适配器。嵌入式解释器的
                // sys.executable 可能是 Agent-CAD.exe，因此必须指定真正的 python.exe，
                // 否则适配器会递归启动宿主进程。
                const std::wstring pythonExecutable = std::wstring(AGENTCAD_PY_HOME) + L"/python.exe";
                debugpy.attr("configure")(py::arg("python") = py::cast(pythonExecutable), py::arg("subProcess") = false);
                debugpy.attr("listen")(py::make_tuple("127.0.0.1", port));

                const char *waitForClient = std::getenv("AGENTCAD_PY_DEBUG_WAIT");
                if (waitForClient && std::string(waitForClient) == "1")
                    debugpy.attr("wait_for_client")();
            }
        }
        catch (const py::error_already_set &error)
        {
            // 在 GIL 和解释器仍然有效时取出异常文本，避免 Python 引用跨越 DLL 生命周期。
            throw std::runtime_error(error.what());
        }
        released_ = std::make_unique<py::gil_scoped_release>();
    }

    /// 在持有 GIL 时运行宿主动作，返回输出、插件列表和执行状态。
    /// @param action 调度动作名称。
    /// @param argument 传给动作的文本参数。
    /// @param host 本次调用的当前文档上下文，可为空。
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
                // SDK 入口在当前 GIL 和文档上下文中运行，结果转换为宿主可持有的 C++ 值。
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

    /// 在引擎 DLL 内析构解释器实例。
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

/// 创建与 V10 宿主接口匹配的 Python 引擎。
/// @param packageRoot SDK Python 包所在目录。
extern "C" __declspec(dllexport) Engine *createCadPythonV10(const std::wstring &packageRoot)
{
    return new Interpreter(packageRoot);
}
} // namespace agentcad::scripts
