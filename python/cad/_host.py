"""由 C++ 适配层调用。只加载用户明确选择的本地可信脚本与清单。"""
from contextlib import redirect_stdout, redirect_stderr
import inspect
import io
import json
from pathlib import Path
import re
import runpy

import cad
from . import _console, _recording

_plugins = {}
_commands = {}
_pending = None
_reserved = {"LINE", "CIRCLE", "CHPROP", "MOVE", "ERASE", "ZOOM_EXTENTS", "UNDO", "REDO", "LAYER",
             "ARC", "RECT", "RECTANG", "RECTANGLE", "PLINE", "POLYLINE", "COPY", "ROTATE", "OFFSET", "TRIM",
             "C", "CLOSE", "U", "LAYLOCK", "LAYUNLOCK", "LAYON", "LAYOFF", "STARTPOINT", "ENDPOINT", "CENTER", "RADIUS"}


def _command_name(name):
    key = name.upper()
    if not re.fullmatch(r"[A-Z][A-Z0-9_]{0,63}", key):
        raise ValueError("命令名必须以英文字母开头，最多 64 个英文字母、数字或下划线")
    if key in _reserved or key in _commands:
        raise ValueError(f"命令已存在 {key}")
    return key


def register(name):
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
        _pending[key] = fn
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
        elif action in ("script", "command", "recording_play"):
            cad._generation = object()
            cad._rejected = False
            try:
                if action == "script":
                    runpy.run_path(str(Path(argument).resolve(strict=True)), run_name="__main__")
                elif action == "recording_play":
                    # 临时名字空间与控制台分开。回放、文件和插件使用同一个宿主事务边界。
                    payload = json.loads(argument)
                    order = payload.get("order")
                    scope = {"__name__": "__main__" if order is None else "cad_recording"}
                    exec(compile(payload["source"], "<绘图回放>", "exec", dont_inherit=True), scope)
                    if order is not None:
                        selected = cad.context.selection
                        scope["draw_recording"](targets=tuple(selected[i] for i in order))
                elif _commands[argument]() is not None:
                    raise TypeError("插件命令必须返回 None")
                if cad._rejected:
                    raise RuntimeError("命令包含失败的编辑，已拒绝提交")
            finally:
                cad._generation = None
        else:
            raise ValueError("未知宿主操作")
    return {"ok": True, "output": stream.getvalue(), "plugins": list(_plugins.values())}
