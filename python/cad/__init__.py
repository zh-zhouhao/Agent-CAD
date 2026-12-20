"""宿主内同步 CAD API。每次命令结束后，本次调用的文档和实体代理失效。"""
from contextlib import contextmanager
from math import isfinite
from types import SimpleNamespace

import _cad_native as _native

_generation = None
_rejected = False


def _number(value):
    if isinstance(value, bool) or not isinstance(value, (float, int)) or not isfinite(value):
        raise ValueError("坐标与半径必须为有限数字")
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
    def __init__(self):
        self._generation = _generation

    def _check(self):
        if self._generation is None or self._generation is not _generation:
            raise ReferenceError("文档或实体代理已失效，请从当前命令重新获取")


class Entity(_Reference):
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

    def __getattr__(self, name):
        if name not in ("start", "end", "center", "radius", "normal", "start3d", "end3d", "center3d"):
            raise AttributeError(name)
        info = self._data()
        key = name.removesuffix("3d")
        if key not in info:
            raise AttributeError(name)
        value = info[key]
        if key in ("start", "end", "center") and key == name:
            if value[2] != 0 or info["normal"] != (0, 0, 1):
                raise ValueError("空间几何请使用 3d 属性")
            return value[:2]
        return value


class _Layers(_Reference):
    def __iter__(self):
        self._check()
        return iter(SimpleNamespace(name=name) for name in _native.layers())

    def get(self, name):
        return next((layer for layer in self if layer.name.casefold() == name.casefold()), None)

    def ensure(self, name):
        found = self.get(name)
        if found is None:
            _write(_native.ensure, name)
            found = self.get(name)
        return found


class Document(_Reference):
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
    def active_document(self):
        return Document() if _generation is not None else None

    @property
    def selection(self):
        return tuple(Entity(handle) for handle in _native.selection())


class _Draw:
    def line(self, start, end, layer="0"):
        return Entity(_write(lambda: _native.line(_point(start), _point(end), layer)))

    def circle(self, center, radius, layer="0", normal=(0, 0, 1)):
        def create():
            if _point(normal) != (0, 0, 1):
                raise ValueError("仅允许正 Z 法向")
            return _native.circle(_point(center), _number(radius), layer)
        return Entity(_write(create))


class _Operations:
    def execute(self, name, **params):
        return _write(self._execute, name.upper(), params)

    def _execute(self, name, params):
        created = None
        if name == "LINE":
            created = draw.line(**params)
            changed = 1
        elif name == "CIRCLE":
            created = draw.circle(**params)
            changed = 1
        elif name == "ZOOM_EXTENTS" and not params:
            _native.fit()
            changed = 0
        else:
            entities = params.pop("entities", context.selection)
            handles = list(dict.fromkeys(entity.id for entity in entities))
            if name == "CHPROP" and set(params) == {"layer"}:
                changed = _native.change(handles, params["layer"])
            elif name == "MOVE" and set(params) == {"delta"}:
                changed = _native.move(handles, _point(params["delta"]))
            elif name == "ERASE" and not params:
                changed = _native.erase(handles)
            else:
                raise ValueError("不支持该命令或参数")
        return SimpleNamespace(status="ok", changed_count=changed, entity=created)


def command(name):
    from ._host import register
    return register(name)


context = _Context()
draw = _Draw()
ops = _Operations()
