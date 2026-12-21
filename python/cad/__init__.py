"""宿主内同步 CAD API。每次命令结束后，本次调用的文档和实体代理失效。"""
from contextlib import contextmanager
from math import isfinite
from types import SimpleNamespace
from typing import NamedTuple

import _cad_native as _native

_generation = None
_rejected = False
_parameters = {}


def _number(value):
    if isinstance(value, bool) or not isinstance(value, (float, int)) or not isfinite(value):
        raise ValueError("请输入有限数字")
    return float(value)


def _point(value):
    if not isinstance(value, (list, tuple)) or len(value) not in (2, 3):
        raise ValueError("需要二维或三维坐标")
    return tuple(map(_number, value)) + ((0.0,) if len(value) == 2 else ())


def _write(operation, *args):
    global _rejected
    try:
        return operation(*args)
    except BaseException:
        _rejected = True
        raise


class _Reference:
    __slots__ = ("_generation",)

    def __init__(self):
        self._generation = _generation

    def _check(self):
        if self._generation is None or self._generation is not _generation:
            raise ReferenceError("文档或实体代理已失效，请从当前命令重新获取")


class Entity(_Reference):
    # 禁止 Python 悄悄创建同名属性。所有几何写入必须经过宿主事务和可写性检查。
    __slots__ = ("_handle",)

    def __init__(self, handle):
        super().__init__()
        self._handle = handle

    def _data(self):
        self._check()
        try:
            return _native.entity(self._handle)
        except IndexError as exc:
            raise ReferenceError("对象已删除") from exc

    @property
    def id(self):
        self._data()
        return self._handle

    @property
    def type(self):
        return self._data()["type"]

    @property
    def layer(self):
        return self._data()["layer"]

    @layer.setter
    def layer(self, name):
        _write(_native.change, [self.id], name)

    def delete(self):
        _write(_native.erase, [self.id])

    def interferes(self, other):
        """只读检查两个可见实体是否存在重叠体积，允许查询锁定层。"""
        if not isinstance(other, Entity) or self.type != "3DSOLID" or other.type != "3DSOLID":
            raise ValueError("干涉检查需要两个三维实体")
        if self.id == other.id:
            raise ValueError("干涉检查需要两个不同的实体")
        return _native.interferes(self.id, other.id)

    def inspect_solid(self):
        """读取实体有效性、去重拓扑计数、表面积、体积和均质体质心。"""
        if self.type != "3DSOLID":
            raise ValueError("请选择一个三维实体")
        return _native.inspect_solid(self.id)

    def clearance_to(self, other):
        """返回间距 distance 和一对最近点 first、second。相切和干涉都可能为零。"""
        if not isinstance(other, Entity) or self.type != "3DSOLID" or other.type != "3DSOLID" or self.id == other.id:
            raise ValueError("间距测量需要两个不同的三维实体")
        return _native.clearance(self.id, other.id)

    def _field(self, name):
        info = self._data()
        if name not in info:
            raise AttributeError(f"{info['type']} 没有属性 {name}")
        return info[name]

    def _xy(self, name):
        point = self._field(name)
        if point[2] != 0 or self.normal != (0, 0, 1):
            raise ValueError("空间几何请使用 3d 属性")
        return point[:2]

    @property
    def points(self):
        info = self._data()
        if "points" not in info:
            raise AttributeError("仅多段线具有顶点")
        if not info["planar"]:
            raise ValueError("该多段线不支持二维直段编辑，请读取 points3d 和 bulges")
        return tuple(point[:2] for point in info["points"])

    bounds3d = property(lambda self: self._field("bounds3d"))
    volume = property(lambda self: self._field("volume"))
    position = property(lambda self: self._xy("position"))
    position3d = property(lambda self: self._field("position"))
    text = property(lambda self: self._field("text"))
    height = property(lambda self: self._field("height"))
    rotation = property(lambda self: self._field("rotation"))
    block_name = property(lambda self: self._field("block_name"))
    scale = property(lambda self: self._field("scale"))
    measurement = property(lambda self: self._field("measurement"))
    dimension_kind = property(lambda self: self._field("dimension_kind"))
    first3d = property(lambda self: self._field("first"))
    second3d = property(lambda self: self._field("second"))
    location3d = property(lambda self: self._field("location"))

    def set_text(self, text, *, height=None, rotation=None):
        _write(lambda: _native.set_text(self.id, text, self.height if height is None else _number(height),
                                        self.rotation if rotation is None else _number(rotation)))

    points3d = property(lambda self: self._field("points"))
    bulges = property(lambda self: tuple(self._field("bulges")))
    closed = property(lambda self: self._field("closed"))
    start_angle = property(lambda self: self._field("start_angle"))
    sweep_angle = property(lambda self: self._field("sweep_angle"))
    planar = property(lambda self: self._field("planar"))

    def _set_point(self, name, value):
        _write(lambda: _native.set_point(self.id, name, _point(value)))

    start3d = property(lambda self: self._field("start"))
    end3d = property(lambda self: self._field("end"))
    center3d = property(lambda self: self._field("center"))
    normal = property(lambda self: self._field("normal"))
    start = property(lambda self: self._xy("start"), lambda self, v: self._set_point("start", v))
    end = property(lambda self: self._xy("end"), lambda self, v: self._set_point("end", v))
    center = property(lambda self: self._xy("center"), lambda self, v: self._set_point("center", v))

    @property
    def radius(self):
        return self._field("radius")

    @radius.setter
    def radius(self, value):
        _write(lambda: _native.set_radius([self.id], _number(value)))


class Layer(_Reference):
    __slots__ = ("_name",)

    def __init__(self, name):
        super().__init__()
        self._name = name

    @property
    def name(self):
        self._check()
        return self._name

    def _set(self, lock, value):
        if not isinstance(value, bool):
            raise ValueError("图层状态必须是布尔值")
        return _native.set_layer(self.name, lock, value if lock else not value)

    @property
    def locked(self):
        return _native.layer_state(self.name)[0]

    @locked.setter
    def locked(self, value):
        _write(self._set, True, value)

    @property
    def visible(self):
        return _native.layer_state(self.name)[1]

    @visible.setter
    def visible(self, value):
        _write(self._set, False, value)

    @property
    def frozen(self):
        return _native.layer_state(self.name)[2]


class _Layers(_Reference):
    def __iter__(self):
        self._check()
        return iter(tuple(Layer(name) for name in _native.layers()))

    def get(self, name):
        return next((layer for layer in self if layer.name.casefold() == name.casefold()), None)

    def ensure(self, name):
        found = self.get(name)
        if found is None:
            _write(_native.ensure, name)
            found = self.get(name)
        return found


class BlockInfo(NamedTuple):
    name: str
    references: int
    has_attributes: bool


class _Blocks(_Reference):
    def __iter__(self):
        self._check()
        return iter(tuple(BlockInfo(name, *info) for name, info in _native.blocks().items()))

    def get(self, name):
        return next((b for b in self if b.name.casefold() == name.casefold()), None)

    def define(self, name, base, entities=None):
        self._check()
        _write(lambda: _native.define_block(name, _point(base), _ids(context.selection if entities is None else entities)))

    def insert(self, name, position, scale=1, rotation=0, layer="0"):
        self._check()
        return Entity(_write(lambda: _native.insert(name, _point(position), _number(scale), _number(rotation), layer)))

    def rename(self, name, new_name):
        self._check()
        _write(_native.rename_block, name, new_name)

    def delete(self, name):
        self._check()
        _write(_native.delete_block, name)


class Document(_Reference):
    @property
    def blocks(self):
        self._check()
        return _Blocks()

    @property
    def has_working_file(self):
        self._check()
        return _native.has_working_file()

    @property
    def name(self):
        self._check()
        return _native.name()

    @property
    def path(self):
        self._check()
        return _native.path()

    @property
    def layers(self):
        self._check()
        return _Layers()

    @property
    def model_space(self):
        self._check()
        return tuple(Entity(handle) for handle in _native.handles())

    def entity(self, handle):
        self._check()
        entity = Entity(handle)
        entity._data()
        return entity

    @contextmanager
    def transaction(self, name):
        # 宿主在最外层命令退出时统一提交，内层范围没有独立保存点。
        global _rejected
        self._check()
        try:
            yield self
        except BaseException:
            _rejected = True
            raise


class _Context:
    @property
    def parameters(self):
        """本次插件命令确认的数值副本，不跨命令保留。"""
        return _parameters.copy()

    @property
    def active_document(self):
        return Document() if _generation is not None else None

    @property
    def selection(self):
        return tuple(Entity(handle) for handle in _native.selection())


class _Draw:
    def box(self, corner, length, width, height, layer="0"):
        """以世界坐标最小角和沿 X、Y、Z 的三个尺寸创建长方体。"""
        return Entity(_write(lambda: _native.box(_point(corner), _number(length), _number(width),
                                                  _number(height), layer)))

    def cylinder(self, base, radius, height, layer="0"):
        """从底面圆心沿 +Z 创建圆柱。"""
        return Entity(_write(lambda: _native.cylinder(_point(base), _number(radius), _number(height), layer)))

    def sphere(self, center, radius, layer="0"):
        return Entity(_write(lambda: _native.sphere(_point(center), _number(radius), layer)))

    def extrude(self, profile, height, layer="0"):
        """拉伸平面圆或闭合直线段多段线，负高度沿 -Z，保留轮廓。"""
        return Entity(_write(lambda: _native.extrude(profile.id, _number(height), layer)))

    def text(self, position, text, height=3.5, rotation=0, layer="0"):
        return Entity(_write(lambda: _native.text(_point(position), text, _number(height), _number(rotation), layer)))

    def dim_aligned(self, first, second, location, layer="0"):
        return Entity(_write(lambda: _native.dimension("aligned", _point(first), _point(second),
                                                        _point(location), 0, 0, layer)))

    def dim_linear(self, first, second, location, angle=0, layer="0"):
        return Entity(_write(lambda: _native.dimension("linear", _point(first), _point(second),
                                                        _point(location), _number(angle), 0, layer)))

    def dim_radius(self, center, chord, leader=0, layer="0"):
        return Entity(_write(lambda: _native.dimension("radius", _point(center), _point(chord),
                                                        (0, 0, 0), 0, _number(leader), layer)))

    def dim_diameter(self, center, chord, leader=0, layer="0"):
        return Entity(_write(lambda: _native.dimension("diameter", _point(center), _point(chord),
                                                        (0, 0, 0), 0, _number(leader), layer)))

    def line(self, start, end, layer="0"):
        return Entity(_write(lambda: _native.line(_point(start), _point(end), layer)))

    def polyline(self, points, closed=False, layer="0"):
        def create():
            if not isinstance(closed, bool):
                raise ValueError("closed 必须是布尔值")
            return _native.polyline([_point(p) for p in points], closed, layer)
        return Entity(_write(create))

    def rectangle(self, first, opposite, layer="0"):
        return Entity(_write(lambda: _native.rectangle(_point(first), _point(opposite), layer)))

    def arc(self, start, through, end, layer="0"):
        return Entity(_write(lambda: _native.arc(_point(start), _point(through), _point(end), layer)))

    def circle(self, center, radius, layer="0", normal=(0, 0, 1)):
        def create():
            if _point(normal) != (0, 0, 1):
                raise ValueError("仅允许正 Z 法向")
            return _native.circle(_point(center), _number(radius), layer)
        return Entity(_write(create))


class SnapHit(NamedTuple):
    kind: str
    point: tuple[float, float]


class _Snap:
    def nearest(self, point, tolerance, base=None):
        """按图形单位查询本次编辑后的模型，忽略不可见图层。"""
        result = _native.nearest(_point(point), _number(tolerance), None if base is None else _point(base))
        return None if result is None else SnapHit(*result)

    def orthogonal(self, base, point):
        return _native.orthogonal(_point(base), _point(point))


def _result(handles):
    entities = tuple(Entity(handle) for handle in handles)
    return SimpleNamespace(status="ok", changed_count=len(entities),
                           entity=entities[0] if entities else None, entities=entities)


def _ids(entities):
    return list(dict.fromkeys(entity.id for entity in entities))


def _count(value):
    if type(value) is not int or not 1 <= value <= 10001:
        raise ValueError("阵列数量必须是 1 至 10001 的整数")
    return value


class _Operations:
    def execute(self, name, **params):
        return _write(self._execute, name.upper(), params)

    def _execute(self, name, params):
        if name == "DIMVERTICAL":
            return _result([draw.dim_linear(**params, angle=90).id])
        if name in ("VISO", "VTOP", "VFRONT", "VRIGHT", "VLEFT", "VBACK", "VBOTTOM",
                    "ZOOM_SELECTION", "ISOLATEOBJECTS", "HIDEOBJECTS", "SHOWALL") and not params:
            _native.view(name)
            return _result([])
        if name == "SCALE3D" and set(params) == {"target", "factors"}:
            factors = params["factors"]
            if not isinstance(factors, (tuple, list)):
                factors = (factors,) * 3
            if len(factors) != 3:
                raise ValueError("请提供统一比例或 X、Y、Z 三个比例")
            values = tuple(map(_number, factors))
            if min(values) <= 0 or values == (1.0, 1.0, 1.0):
                raise ValueError("缩放比例必须为正且不能全部为 1")
            return _result([_native.scale3d(params["target"].id, values)])
        if name == "ROTATE3D" and set(params) == {"target", "first", "second", "angle"}:
            return _result([_native.rotate3d(params["target"].id, _point(params["first"]),
                                             _point(params["second"]), _number(params["angle"]))])
        if name in ("UNION", "SUBTRACT", "INTERSECT"):
            if set(params) != {"target", "tool"}:
                raise ValueError("实体布尔运算需要明确指定 target 和 tool")
            return _result([_native.combine(name, params["target"].id, params["tool"].id)])
        creators = {"BOX": draw.box, "CYLINDER": draw.cylinder, "SPHERE": draw.sphere, "EXTRUDE": draw.extrude,
                    "TEXT": draw.text, "DIMALIGNED": draw.dim_aligned, "DIMLINEAR": draw.dim_linear,
                    "DIMRADIUS": draw.dim_radius, "DIMDIAMETER": draw.dim_diameter, "LINE": draw.line, "CIRCLE": draw.circle, "ARC": draw.arc,
                    "PLINE": draw.polyline, "POLYLINE": draw.polyline,
                    "RECT": draw.rectangle, "RECTANG": draw.rectangle, "RECTANGLE": draw.rectangle}
        if name in creators:
            return _result([creators[name](**params).id])
        if name == "EXTEND" and set(params) in ({"target", "pick"}, {"target", "pick", "boundaries"}):
            edges = _ids(params.get("boundaries", context.selection))
            return _result(_native.extend(params["target"].id, edges, _point(params["pick"])))
        if name == "FILLET" and set(params) == {"first", "pick1", "second", "pick2", "radius"}:
            return _result(_native.fillet(params["first"].id, _point(params["pick1"]),
                                          params["second"].id, _point(params["pick2"]), _number(params["radius"])))
        if name == "TRIM" and set(params) in ({"target", "pick"}, {"target", "pick", "cutters"}):
            cutters = _ids(params.get("cutters", context.selection))
            if not cutters:
                raise ValueError("请指定修剪边界")
            return _result(_native.trim(params["target"].id, cutters, _point(params["pick"])))
        if name in ("LAYLOCK", "LAYUNLOCK", "LAYON", "LAYOFF") and set(params) == {"layer"}:
            layer = _Layers().get(params["layer"])
            if layer is None:
                raise ValueError("图层不存在")
            changed = layer._set(name in ("LAYLOCK", "LAYUNLOCK"), name in ("LAYLOCK", "LAYON"))
        elif name == "ZOOM_EXTENTS" and not params:
            _native.fit()
            changed = 0
        else:
            entities = params.pop("entities", context.selection)
            handles = _ids(entities)
            if name in ("COPY", "ROTATE", "OFFSET") and not handles:
                raise ValueError("请指定待编辑对象或先在宿主中选择")
            if name == "MIRROR" and set(params) == {"first", "second"}:
                return _result(_native.mirror(handles, _point(params["first"]), _point(params["second"])))
            if name in ("ARRAY", "ARRAYRECT") and set(params) == {"rows", "columns", "dx", "dy"}:
                return _result(_native.array_rect(handles, _count(params["rows"]), _count(params["columns"]),
                                                  _number(params["dx"]), _number(params["dy"])))
            if name == "ARRAYPOLAR" and set(params) in ({"center", "count"}, {"center", "count", "angle"}):
                return _result(_native.array_polar(handles, _point(params["center"]), _count(params["count"]),
                                                   _number(params.get("angle", 360))))
            if name == "COPY" and set(params) == {"delta"}:
                return _result(_native.copy(handles, _point(params["delta"])))
            if name == "ROTATE" and set(params) == {"base", "angle"}:
                return _result(_native.rotate(handles, _point(params["base"]), _number(params["angle"])))
            if name == "OFFSET" and set(params) in ({"distance"}, {"distance", "side"}):
                if len(handles) != 1:
                    raise ValueError("一次只能偏移一条曲线")
                side = params.get("side")
                return _result(_native.offset(handles[0], _number(params["distance"]),
                                              None if side is None else _point(side)))
            if name == "CHPROP" and set(params) == {"layer"}:
                changed = _native.change(handles, params["layer"])
            elif name == "MOVE" and set(params) == {"delta"}:
                changed = _native.move(handles, _point(params["delta"]))
            elif name == "RADIUS" and set(params) == {"radius"}:
                changed = _native.set_radius(handles, _number(params["radius"]))
            elif name == "ERASE" and not params:
                changed = _native.erase(handles)
            else:
                raise ValueError("不支持该命令或参数")
        return SimpleNamespace(status="ok", changed_count=changed, entity=None, entities=())


def command(name, *, parameters=None):
    from ._host import register
    return register(name, parameters)


context = _Context()
draw = _Draw()
ops = _Operations()
snap = _Snap()
