"""交互执行只复用本图的名字空间。每次执行由宿主重新绑定当前数据库和选集。"""
from collections import deque
from contextlib import redirect_stderr, redirect_stdout
import io
import linecache
import sys
import traceback

import cad


class _Output(io.StringIO):
    """限制单次控制台输出，避免长循环的日志淹没 UI。"""

    def write(self, text):
        """执行 write 操作，并返回调用方需要的结果。"""
        remaining = 65536 - self.tell()
        if remaining > 0:
            super().write(text[:remaining])
            if len(text) > remaining:
                super().write("\n… 本次输出已截断 …\n")
        elif remaining == 0 and text:
            super().write("\n… 本次输出已截断 …\n")
        return len(text)


class _Console:
    def __init__(self):
        """初始化 _Console 的运行时状态。"""
        self.generation = object()
        self.scope = {"__name__": "__main__", "cad": cad}
        self.sources = deque()
        self.counter = 0

    def remember(self, key, source):
        # 为控制台中定义的函数保留近期源码，后续异常仍能指向原输入行。
        """保存指定控制台会话的源码历史。"""
        self.counter += 1
        name = f"<Agent-CAD {key[:8]} [{self.counter}]>"
        while len(self.sources) >= 32:
            linecache.cache.pop(self.sources.popleft(), None)
        self.sources.append(name)
        linecache.cache[name] = (len(source), None, source.splitlines(True), name)
        return name

    def display(self, value):
        """把 Python 值转换为控制台可读文本。"""
        if value is not None:
            print(repr(value))
            self.scope["_"] = value


_sessions = {}


def forget(key):
    """清理指定控制台会话的历史状态。"""
    session = _sessions.pop(key, None)
    if session is not None:
        for name in session.sources:
            linecache.cache.pop(name, None)
        session.scope.clear()


def execute(key, mode, source):
    """执行一个已注册的 CAD 操作或宿主动作。"""
    if mode not in ("line", "block") or not key:
        raise ValueError("无效的 Python 控制台请求")
    if key not in _sessions:
        _sessions[key] = _Console()
    session = _sessions[key]
    stream = _Output()
    filename = session.remember(key, source)
    old_display, old_input = sys.displayhook, sys.stdin
    # 只有本图控制台能再次激活自己的代理。普通文件、插件和其他图纸仍各自隔离。
    cad._generation = session.generation
    cad._rejected = False
    try:
        sys.displayhook = session.display
        sys.stdin = io.StringIO()  # input() 不可阻塞 GUI 主线程。
        with redirect_stdout(stream), redirect_stderr(stream):
            code = compile(source + "\n", filename, "single" if mode == "line" else "exec",
                           dont_inherit=True)
            exec(code, session.scope, session.scope)
            if cad._rejected:
                raise RuntimeError("本次输入包含失败的编辑，已拒绝提交")
        return True, stream.getvalue()
    except BaseException as error:
        # 先保留用户 print 的内容，再给出代码行与异常。SystemExit 也不能结束桌面进程。
        details = traceback.format_exception(type(error), error, error.__traceback__.tb_next)
        output = stream.getvalue()
        if output and not output.endswith("\n"):
            output += "\n"
        return False, output + "".join(details)
    finally:
        cad._generation = None
        sys.displayhook, sys.stdin = old_display, old_input
