# 05　Python 交互控制台

在 CAD 工作区按 **Ctrl+Shift+P**，或点 **Python → Python 控制台**。首次打开会弹出独立窗口，可以拖到第二块屏幕，也可以停靠。顶部显示当前图纸，执行前先核对图名。没有打开图纸时，请先新建或打开一张图。

![同一张图纸中，单行设置半径，多行用这个半径画三个圆](assets/python-console.png)

## 0　模块关系与调用树

控制台窗口与 CAD 原生命令窗口分开，提交时仍复用同一张图和同一事务边界。

```mermaid
flowchart TB
    Console[PythonConsole] --> Controller[ScriptController]
    Controller --> Engine[CPython Engine]
    Engine --> Host[python/cad/_host.py]
    Host --> SDK[cad SDK]
    SDK --> Context[宿主 Context 回调]
    Context --> Session[Session 事务]
```

```text
单行 Enter / 多行 Ctrl+Enter
└─ PythonConsole::run
   └─ ScriptController::console
      └─ ScriptController::execute
         └─ engine.run
            └─ cad._host.dispatch
               └─ Session::runCommand
```

## 1　按用途选择输入位置

| 想做什么 | 在哪里操作 | 如何执行 |
| --- | --- | --- |
| 查实体数量、试一条语句 | Python 窗口中间的 `>>>` 输入框 | 按 **Enter** 或点“执行”。输入表达式会直接显示结果 |
| 粘贴整段代码、编写循环或函数 | Python 窗口下方的多行编辑器 | 按 **Ctrl+Enter** 或点“运行全部”。有选区时只运行选区 |
| 运行已有的 `.py` | 主窗口按 **Ctrl+Shift+R**，选择文件 | 在 Python 窗口查看文件名、输出和报错。保留原有编辑器草稿 |
| 输入 `LINE`、`UNDO` 等 CAD 命令或已注册的插件命令 | 主窗口按 **Ctrl+9** | 在 CAD 命令行回车。命令历史与 Python 交互记录分别维护 |

## 2　从一行开始试

新建一张空白图。在 `>>>` 后输入 `r = 4`，按 Enter。再输入 `r * 2`，按 Enter，结果应为 `8`。输入 `_` 可以读取上一次非空表达式结果。

控制台已经导入 `cad`。把下面这段粘到多行编辑器，按 Ctrl+Enter。

```python
for x in (10, 30, 50):
    cad.draw.circle((x, 10), r)
print("已绘制", len(cad.context.active_document.model_space), "个圆")
cad.ops.execute("ZOOM_EXTENTS")
```

应看到三个半径为 4 的圆。回到 CAD 主窗口，点工具栏“撤销”，三个圆一起撤回。再在单行框里输入 `r`，仍然能读到 `4`。多行编辑器按脚本方式执行，查看计算结果请用 `print(...)`。

## 3　直接粘贴绘制零件的代码

在空白图中把下面整段粘贴到多行编辑器。确认按钮显示“运行全部”，再按 Ctrl+Enter。

```python
import cad

doc = cad.context.active_document

with doc.transaction("绘制零件"):
    doc.layers.ensure("零件")
    cad.draw.line((0, 0), (100, 0), layer="零件")
    cad.draw.circle((50, 30), 15, layer="零件")

cad.ops.execute("ZOOM_EXTENTS")
```

在单行框输入 `len(doc.model_space)`，空白图首次执行后应得到 `2`。再次运行会重复绘制。若只想检查结果，可用 Ctrl+Shift+R 选择工程里的 `python/examples/inspect_current.py`，输出中应有一个 `LINE` 和一个 `CIRCLE`。

## 4　编辑、历史与报错

- **向上、向下** 在单行框翻阅本图最近 200 条单行历史，返回末尾可找回草稿。**Esc** 清空本行。**Shift+Enter** 把本行移到多行编辑器。
- **粘贴不会执行代码**。误把多行文本粘到单行框时，文本会转入下方编辑器。若已有草稿，新内容会追加并选中，便于单独执行。
- **编辑器内 Enter 换行**，沿用上一行缩进。行尾为冒号时多缩进四个空格。Tab 补齐到下一个四列位置。选择一段可独立执行的完整代码后，“运行全部”会变成“运行选区”。
- **错误显示在上方记录区**，包括出错前已经打印的内容、异常类型和代码行号。运行选区时行号对应原编辑器。改好后可直接重试。单次交互输出超过 65,536 个字符时截断，记录区最多保留 1,800 个文本段落。
- **清空输出** 保留变量和草稿。**重置变量** 清除本图的交互变量，并重新提供 `cad`。这两个按钮都不会修改图纸。

## 5　图纸、撤销与权限

每张打开的图纸有各自的单行历史、输出、草稿和交互变量。关闭控制台后可以重新打开继续使用。切换图纸时，窗口自动跟随当前标签。关闭图纸或退出程序会清除相应会话，**需要长期保留的代码请另存为脚本文件**。布局设置只记录面板位置与可见性。

同图的单行和多行可以连续使用 `doc`、`hole` 等变量。已删除的对象不可继续访问。选择对象后请重新读取 `cad.context.selection`。脚本文件和插件命令使用各自的名字空间，不能直接读取控制台定义的 `r` 等变量。

每次提交至多产生一步图纸撤销。只读查询不占用撤销步。发生未处理异常或宿主拒绝编辑时，整次图形修改回滚。Python 变量、已写入的外部文件和网络操作不随图纸撤销或回滚。

只执行已确认可信的代码。不同图纸共用同一个 Python 解释器和已导入模块，代码具有当前用户权限。脚本在界面线程同步运行，耗时计算会暂时阻塞窗口。控制台没有交互式标准输入，`input()` 会得到文件结束异常。

## 6　工程入口与验证

| 工程内路径 | 阅读重点 |
| --- | --- |
| `coding/app/workspace/workspace_docks.cpp`、`workspace_actions.cpp` | 注册独立的 `cad.python` 面板，处理菜单、快捷键、浮动和布局恢复 |
| `coding/app/scripting/python_console.cpp`、`coding/app/ui/python_editor.cpp` | 每图的输入与输出、粘贴分流、行号、高亮、缩进和运行选区 |
| `coding/app/scripting/script_controller.cpp`、`coding/python/engine.cpp` | 提交前绑定当前文档和选择，通过原生命令事务接收结果与错误 |
| `python/cad/_console.py`、`python/cad/_host.py` | 按图纸实例保存变量，捕获输出，保留异常位置，关闭图纸时清理 |
| `coding/app/tests/python_cases.cpp` | `PythonHost.Console*` 覆盖窗口分离、粘贴、选区、文件脚本、切图、回滚、工程重开和布局恢复 |

按[构建指南](../package_tools/README.md)运行桌面测试，重点核对 `PythonHost.Console*` 的输出和撤销行为。
