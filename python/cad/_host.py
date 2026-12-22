"""由宿主内嵌的 Python 引擎调用。只加载用户明确选择的本地可信脚本与清单。"""
from contextlib import redirect_stdout, redirect_stderr
import inspect
import io
import json
from pathlib import Path
import re
import runpy

import cad
from . import _agent_tools, _assistant, _console, _recording

_plugins = {}
_commands = {}
_pending = None
_reserved = {"INTERFERE", "ROTATE3D", "SCALE3D", "EDIT3D", "BOX", "CYLINDER", "SPHERE", "EXTRUDE", "UNION", "SUBTRACT", "INTERSECT",
             "ZOOM_SELECTION", "ISOLATEOBJECTS", "HIDEOBJECTS", "SHOWALL",
             "CHECK3D", "DIST3D", "FACEINFO", "EDGEINFO", "VERTEXINFO",
             "MODE2D", "MODE3D", "SHADE", "VISO", "VTOP", "VFRONT", "VRIGHT", "VLEFT", "VBACK", "VBOTTOM", "HIDE", "WIREFRAME",
             "TEXT", "TEXTEDIT", "DIMLINEAR", "DIMVERTICAL", "DIMALIGNED", "DIMRADIUS", "DIMDIAMETER",
             "BLOCK", "BLOCKS", "INSERT", "RENAMEBLOCK", "DELETEBLOCK", "MIRROR", "ARRAY", "ARRAYRECT",
             "ARRAYPOLAR", "EXTEND", "FILLET", "LINE", "CIRCLE", "CHPROP", "MOVE", "ERASE", "ZOOM_EXTENTS", "UNDO", "REDO", "LAYER",
             "ARC", "RECT", "RECTANG", "RECTANGLE", "PLINE", "POLYLINE", "COPY", "ROTATE", "OFFSET", "TRIM",
             "C", "CLOSE", "U", "LAYLOCK", "LAYUNLOCK", "LAYON", "LAYOFF", "STARTPOINT", "ENDPOINT", "CENTER", "RADIUS"}


def _command_name(name):
    key = name.upper()
    if not re.fullmatch(r"[A-Z][A-Z0-9_]{0,63}", key):
        raise ValueError("命令名必须以英文字母开头，最多 64 个英文字母、数字或下划线")
    if key in _reserved or key in _commands:
        raise ValueError(f"命令已存在 {key}")
    return key


def _schema(parameters):
    if parameters is None:
        return {}
    if not isinstance(parameters, dict):
        raise TypeError("命令参数定义需要字典")
    result = {}
    for key, spec in parameters.items():
        if not isinstance(key, str) or not key.isidentifier() or not isinstance(spec, tuple) or len(spec) != 3:
            raise ValueError("命令参数须包含名称、默认值、正数限制")
        label, value, positive = spec
        if not isinstance(label, str) or not label.strip() or type(positive) is not bool:
            raise ValueError("命令参数标签或正数限制无效")
        result[key] = dict(key=key, label=label, value=_recording._number(value, positive), positive=positive)
    return result


def _run_command(name, values=None):
    fn, schema = _commands[name]
    if values is not None and (not isinstance(values, dict) or values.keys() != schema.keys()):
        raise ValueError("命令参数不完整或已过期")
    # 对话框只负责收集数值。执行前再次校验，失败时不得进入插件函数。
    cad._parameters = {
        key: _recording._number(row["value"] if values is None else values[key], row["positive"])
        for key, row in schema.items()
    }
    if fn() is not None:
        raise TypeError("插件命令必须返回 None")


def register(name, parameters=None):
    def decorate(fn):
        if _pending is None:
            raise RuntimeError("只能在插件注册期间声明命令")
        key = _command_name(name)
        if key in _pending:
            raise ValueError(f"命令已存在 {key}")
        if (not inspect.isfunction(fn) or inspect.signature(fn).parameters
                or inspect.iscoroutinefunction(fn) or inspect.isgeneratorfunction(fn)
                or inspect.isasyncgenfunction(fn)):
            raise TypeError("仅支持零参数同步函数")
        _pending[key] = fn, _schema(parameters)
        return fn
    return decorate


def _load(path):
    global _pending
    manifest = Path(path).resolve(strict=True)
    fields = json.loads(manifest.read_text(encoding="utf-8-sig"))
    for key in ("id", "version", "name", "entry"):
        if not isinstance(fields.get(key), str) or not fields[key].strip():
            raise ValueError(f"清单字段无效 {key}")
    if type(fields.get("api_version")) is not int or fields["api_version"] != 1:
        raise ValueError("插件 API 版本不兼容")
    root = manifest.parent
    entry = (root / fields["entry"]).resolve(strict=True)
    if not entry.is_relative_to(root) or not entry.is_file() or entry.suffix.lower() != ".py":
        raise ValueError("入口必须是插件目录内的 Python 文件")
    key = fields["id"]
    previous = _plugins.get(key)
    if previous and (previous["enabled"] or previous["path"] != str(manifest)):
        raise ValueError("插件标识重复")
    if any(p["path"] == str(manifest) and p["id"] != key for p in _plugins.values()):
        raise ValueError("清单标识已变更")
    # 注册阶段没有文档写入权。只有入口全部执行成功后才发布这一批命令。
    _pending = {}
    try:
        runpy.run_path(str(entry), run_name="cad_plugin_" + key)
        if not _pending:
            raise ValueError("插件没有注册命令")
        record = dict(id=key, name=fields["name"], version=fields["version"],
                      path=str(manifest), enabled=True, commands=list(_pending))
        _plugins[key] = record
        _commands.update(_pending)
    finally:
        _pending = None


def dispatch(action, argument):
    stream = io.StringIO()
    with redirect_stdout(stream), redirect_stderr(stream):
        if action.startswith("console:"):
            _, mode, key = action.split(":", 2)
            ok, output = _console.execute(key, mode, argument)
            return {"ok": ok, "output": output, "plugins": list(_plugins.values())}
        if action == "agent_catalog":
            # 工具元数据与文档无关，构造首轮请求不读取图纸。
            return {"ok": True, "output": json.dumps(_agent_tools.catalog(), ensure_ascii=False),
                    "plugins": list(_plugins.values())}
        if action == "command_parameters":
            schema = _commands[argument][1]
            return {"ok": True, "output": json.dumps(list(schema.values()), ensure_ascii=False),
                    "plugins": list(_plugins.values())}
        if action == "recording_source":
            request = json.loads(argument)
            if request.get("command"):
                request["command"] = _command_name(request["command"])
            result = _recording.build(request)
            return {"ok": True, "output": json.dumps(result, ensure_ascii=False),
                    "plugins": list(_plugins.values())}
        if action == "forget_console":
            _console.forget(argument)
        elif action == "load":
            _load(argument)
        elif action == "disable":
            plugin = _plugins[argument]
            if plugin["enabled"]:
                for name in plugin["commands"]:
                    _commands.pop(name, None)
                plugin["enabled"] = False
        elif action in ("script", "command", "parameterized_command", "recording_play",
                         "assistant_plan", "assistant_apply", "agent_tool"):
            cad._generation = object()
            cad._rejected = False
            try:
                if action.startswith("assistant_"):
                    print(json.dumps(_assistant.dispatch(action, json.loads(argument)), ensure_ascii=False, allow_nan=False))
                elif action == "agent_tool":
                    payload = json.loads(argument)
                    result = _agent_tools.execute(payload)
                    print(json.dumps(result, ensure_ascii=False, allow_nan=False))
                elif action == "script":
                    runpy.run_path(str(Path(argument).resolve(strict=True)), run_name="__main__")
                elif action == "recording_play":
                    # 临时名字空间与控制台分开。回放、文件和插件使用同一个宿主事务边界。
                    payload = json.loads(argument)
                    order = payload.get("order")
                    scope = {"__name__": "__main__" if order is None else "cad_recording"}
                    exec(compile(payload["source"], "<绘图回放>", "exec", dont_inherit=True), scope)
                    if order is not None:
                        selected = cad.context.selection
                        if not isinstance(order, list) or any(type(i) is not int or not 0 <= i < len(selected)
                                                              for i in order):
                            raise ValueError("选集已变化，请重新指定回放对象")
                        scope["draw_recording"](targets=tuple(selected[i] for i in order))
                elif action == "parameterized_command":
                    payload = json.loads(argument)
                    _run_command(payload["name"], payload["values"])
                else:
                    _run_command(argument)
                if cad._rejected:
                    raise RuntimeError("命令包含失败的编辑，已拒绝提交")
            finally:
                cad._parameters = {}
                cad._generation = None
        else:
            raise ValueError("未知宿主操作")
    return {"ok": True, "output": stream.getvalue(), "plugins": list(_plugins.values())}
