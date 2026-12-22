# 宿主内 Python 开发

使用 [CAD 启动器](../build_tools/start_cad.bat)。宿主在开图前初始化 CPython，导入依赖内置模块 `_cad_native` 的 `cad` 包并验证 `cad._host.dispatch`。进入工作区后按 Ctrl+Shift+P 打开交互窗口，按 Ctrl+Shift+R 运行本地脚本文件。开发编辑器可将本目录加入分析路径，类型提示见 [__init__.pyi](cad/__init__.pyi)。本机验证环境是 CPython 3.13.1 x64 和 pybind11 3.0.0。

## 按工作场景选择案例

[插件与脚本案例手册](../docs/08_Python插件与脚本案例.md) 收录 12 个脚本和 7 个插件的操作步骤与参数说明。加载清单后，插件命令在底部 CAD 命令栏运行。`.py` 文件用 **Ctrl+Shift+R** 运行。

| 工作场景 | 入口 | 结果 |
| --- | --- | --- |
| 实体建模 | [mounting_plate_3d.py](examples/mounting_plate_3d.py) | 拉伸轮廓、四次差集切孔、切换等轴测，见[三维接口说明](../docs/10_三维实体建模与Python接口.md) |
| 助手复核 | [assistant_holes.py](examples/assistant_holes.py) → Ctrl+Shift+I → 设置 → 知识库与规则 → EX-FLANGE-08 | 配置模型后发送「修正孔位并制表」，确认后修正两个孔和原表三格，一次撤销 |
| 法兰孔系 | [FLANGE](plugins/flange/plugin.json) → [CENTERMARKS、HOLETABLE](plugins/hole_tools/plugin.json) | 框选默认法兰，后两条命令分别填孔径 14，得到 8 组十字和 8 行孔位 |
| 机械出图 | [stepped_shaft.py](examples/stepped_shaft.py) → [sheet_frame.py](examples/sheet_frame.py) | 五段阶梯轴、左端视图、尺寸、A3 横向图框和标题栏 |
| 办公家具 | [office_plan.py](examples/office_plan.py) → [BLOCKCOUNT、BLOCKTAG](plugins/block_tools/plugin.json) | 统计 4 个工位和 6 把会议椅，框选后按空间顺序编号 |
| 建筑柱网 | [COLUMNGRID](plugins/column_grid/plugin.json) | 自定义行列、间距和矩形柱宽（W）、柱高（H） |
| 图纸检查 | [curve_lengths.py](examples/curve_lengths.py)、[check_geometry.py](examples/check_geometry.py) | 按图层汇总长度，检查重合圆、重合线和短线，只读输出 |

## 助手如何复用 Python

模型通过[工具目录](cad/_agent_tools.py)选择查询或修改方案。工具定义与参数校验使用同一份字段表，宿主仅将 `output` 发回模型。预览、对象引用和确认快照留在本机。[孔位检查](cad/_assistant.py)和[几何工具](cad/_assistant_geometry.py)负责计算、写入及事务复核。

绘图复用 `cad.draw`，编辑可调用 `cad.ops.execute` 的 `RADIUS`、`MOVE` 和 `COPY`。孔位表与 HOLETABLE 插件共用 [hole_table.py](cad/hole_table.py)。对象代理只在当前宿主命令内有效。连续对话保留的是宿主验证过的图纸版本和对象标识，每次操作重新读取几何。最终写入前重算方案，在事务内回读核对。

工具入口供宿主编排使用。脚本和插件使用公开的 `cad` API。网关配置和测试见 [CAD 内置 AI 助手与知识库](../docs/09_CAD内置AI助手与知识库.md)。

## 动态操作注册表

`cad.operations.catalog()` 返回 Python SDK、插件和助手的统一能力目录。`source` 表示能力来源，`category` 表示 SDK、插件或助手分类。AI 目录由同一注册表筛选生成：

```python
import cad

for item in cad.operations.catalog(ai_only=True):
    print(item["name"], item["source"], item["parameters"])
```

插件命令使用 `@cad.command`，适合 CAD 命令栏和参数对话框。需要让模型直接调用的业务能力使用 `@cad.operation`，函数接收 `context` 并返回助手约定的结果。这样 SDK 能力与 AI 工具之间通过 `source` 建立可检查的关联，避免只新增 Python 函数却遗漏模型目录。详细调用树见 [14 AI 助手工具注册与源码调用链](../docs/14_AI助手工具注册与源码调用链.md)。

```python
import cad

@cad.operation(
    "plugin_check_wall",
    "检查当前零件的最小壁厚",
    parameters={
        "type": "object",
        "properties": {"minimum": {"type": "number", "minimum": 0}},
        "required": ["minimum"],
        "additionalProperties": False,
    },
)
def check_wall(context):
    minimum = context["arguments"]["minimum"]
    return {"output": {"ok": True, "data": {"minimum": minimum}}, "detail": "壁厚检查完成"}
```

## 在图纸里直接输入

选择 **Python → Python 控制台**。在 `>>>` 后输入 `r = 5` 并回车，再输入 `r * 2`，结果应为 `10`。把下方代码粘到多行编辑器，按 Ctrl+Enter 执行。

```python
for x in (10, 30, 50):
    cad.draw.circle((x, 10), r)
cad.ops.execute("ZOOM_EXTENTS")
```

单行和多行共享本图变量，已导入 `cad`。脚本文件和插件各自使用独立的名字空间。图纸关闭后清除交互会话。操作、报错与撤销见 [05 Python 交互控制台](../docs/05_Python交互控制台.md)。

## 第一次运行

1. 点击“运行脚本”，选择 [inspect_current.py](examples/inspect_current.py)。它读取当前未保存的图形和命令启动时的选择集。
2. 点击“插件”加载 [plate/plugin.json](plugins/plate/plugin.json)，关闭管理器，在命令栏输入 `PLATE`。点击全图或输入 `ZOOM_EXTENTS`。
3. 在一份新图中用默认层绘制两个圆和一条直线，选中它们。加载 [holes/plugin.json](plugins/holes/plugin.json)，输入 `MOVE_HOLES`。两个圆改到 HOLES 层，直线保持原层。再次运行应显示零修改。输入一次 `UNDO` 可撤回本次改层和新建层。
4. 仅选取需要修改的圆，运行 [resize_holes.py](examples/resize_holes.py)。脚本跳过非圆对象，把选中圆的半径统一成 6 个图纸单位。重复执行可查看实际修改数，再输入 `UNDO` 验证一次撤回整批。
5. 选中插件后点“停用 / 启用”。停用清除该插件的命令，重新启用时重读清单和入口。注册状态只保留在当前进程中。
6. 在空白图运行 [drafting_tools.py](examples/drafting_tools.py)，查看带长圆孔的安装板。操作步骤、命令行用法和可运行的 SDK 示例见 [04 二维绘图、编辑与 Python 接口](../docs/04_二维绘图编辑与Python接口.md)。
7. 在新图运行 [dimensioned_plate.py](examples/dimensioned_plate.py)，检查原生尺寸、文字、块定义和三个参照。参见 [07 二维工程制图与 Python 接口](../docs/07_二维工程制图与Python接口.md)。

## 从绘图录制到带参数的插件

按 **Ctrl+Shift+M** 打开录制器，开始录制并绘制零件，再从状态栏停止。导出的 [四孔板脚本](examples/recorded_plate.py) 可通过 Ctrl+Shift+R 运行。要改变默认尺寸，编辑脚本末尾的调用，例如 `draw_recording(insert_x=50, insert_y=30, length=160, height=90)`。完整步骤见 [06 绘图录制与 Python 模板](../docs/06_绘图录制与Python模板.md)。

也可加载 [录制生成的 PLATE4 插件](plugins/recording_PLATE4/plugin.json)，在原生命令行输入 `PLATE4`。弹窗接受本次尺寸和插入点。已有的 `PLATE` 命令保持原行为。

录制模板只提取插入点 X、插入点 Y、长度和高度。每个圆的半径直接使用录制值。

手写插件仍可自行定义参数，并注册同步零参数函数。可在装饰器上声明数值参数，元组依次是显示名、默认值、是否必须大于零。各项都要求有限数值。宿主在执行命令前收集参数，取消不会进入函数。`cad.context.parameters` 返回本次已校验的副本，其他命令和控制台看不到上次输入。

```python
import cad

@cad.command("ADD_HOLE", parameters={"diameter": ("孔径", 10, True)})
def add_hole():
    diameter = cad.context.parameters["diameter"]
    with cad.context.active_document.transaction("绘制定位孔"):
        cad.draw.circle((10, 10), diameter / 2)
```

## 业务脚本示例

将下列代码粘到多行编辑器，或另存为 UTF-8 的 `.py` 文件并从桌面运行。一次执行形成一个顶层命令。

```python
import cad

doc = cad.context.active_document
if doc is not None:
    with doc.transaction("定位孔"):
        doc.layers.ensure("HOLES")
        hole = cad.draw.circle((25, 40), 6, layer="HOLES")
        print(hole.id, hole.center, hole.radius)
        cad.ops.execute("MOVE", entities=[hole], delta=(5, 0))
        print(doc.entity(hole.id).center)
    cad.ops.execute("ZOOM_EXTENTS")
```

| 入口 | 当前行为 |
| --- | --- |
| `cad.context.active_document` | 本次执行的文档代理。可读名称、路径、图层和模型空间。`doc.has_working_file` 表示本次会话已另存工作图，保存仍需通过磁盘与冲突检查 |
| `cad.context.selection` | 每次执行开始时的选择快照。切换选集后要重新读取 |
| `doc.model_space`、`doc.entity(id)` | 枚举直接实体、按当前图纸的句柄重新获取。不会展开块定义 |
| `doc.layers.get(name)`、`ensure(name)` | 查询与按需创建，返回图层代理。`name`、`frozen` 只读，`locked`、`visible` 可读写，状态仅接受布尔值 |
| `cad.draw.line`、`cad.draw.circle` | 默认图层为 0。只允许有限数值、零高程和正 Z 法向，返回实体代理 |
| `entity.layer`、`entity.delete()` | 改层、删除。空间对象的移动和删除会受到平面校验限制 |
| `entity.start`、`end`、`center`、`radius`、`normal` | 二维直线的 `start`、`end` 及二维圆的 `center`、`radius` 可直接赋值。法向只读。空间坐标使用 `start3d`、`end3d`、`center3d`，禁止静默压平 |
| `cad.ops.execute` | 支持 TEXT、DIMLINEAR、DIMVERTICAL、DIMALIGNED、DIMRADIUS、DIMDIAMETER、MIRROR、ARRAY、ARRAYRECT、ARRAYPOLAR、EXTEND、FILLET、LINE、CIRCLE、PLINE、ARC、RECTANG、COPY、ROTATE、OFFSET、TRIM、CHPROP、MOVE、ERASE、ZOOM_EXTENTS、RADIUS、LAYLOCK、LAYUNLOCK、LAYON、LAYOFF。编辑结果提供 `status`、`changed_count` 和结果 `entity`、`entities` |
| `cad.draw.polyline`、`rectangle`、`arc` | 绘制直段多段线、闭合矩形、三点圆弧。圆弧角度按度读取 |
| `cad.snap.nearest`、`orthogonal` | 查询最近的有效捕捉点，或根据基点计算正交坐标。容差按图形单位解释 |
| `@cad.command("名称")` | 插件加载期间注册零参数同步函数，命令名使用英文字母、数字或下划线，以字母开头，函数返回 None |

## 修改未保存的几何与图层

```python
import cad

doc = cad.context.active_document
with doc.transaction("调整定位孔"):
    layer = doc.layers.ensure("定位孔")
    if layer.locked or not layer.visible:
        raise ValueError("请检查定位孔图层的锁定或显隐状态")
    hole = cad.draw.circle((40, 20), 4, layer=layer.name)
    hole.center = (45, 20)
    hole.radius = 5
    axis = cad.draw.line((0, 20), (100, 20))
    axis.end = (110, 20)
    layer.locked = True

cad.ops.execute("ZOOM_EXTENTS")
```

- 圆心和端点接收二维坐标或 Z 为零的三维坐标。不能用写属性绕过锁层、厚度、高程和法向检查。写入后可立即读回，句柄保持不变。
- `cad.ops.execute("RADIUS", entities=circles, radius=6)` 按句柄去重，批量提交一次。省略 `entities` 使用入口选集，显式传空列表时零修改。列表包含非圆会拒绝整批，示例脚本提前筛出圆。数值以图纸单位计。
- `cad.ops.execute("LAYOFF", layer="定位孔")` 隐藏图层，`LAYON` 显示，`LAYLOCK` 锁定，`LAYUNLOCK` 解锁。隐藏与冻结都会令 `visible` 为假，首版无法解冻。脚本文件和插件命令结束后，图层与实体代理失效。在同一图纸的控制台里，可在后续输入中复用仍然有效的对象。
- 构建 `Agent-CAD` 目标会自动生成同版本的 `cad_python.dll` 并复制 `python/cad`。内部引擎版本见[工程开发指南](../docs/01_工程结构与OCCT开发指南.md)，插件清单 `api_version` 仍为 1。

## 精确缩放三维实体

先在画布选中一个实体，再在 Python 控制台运行。缩放以世界轴对齐包围盒的中心为基点，单个正数表示等比，三个正数分别对应 X、Y、Z。非等比缩放也会改变孔的形状。

```python
import cad

part, = cad.context.selection
cad.ops.execute("SCALE3D", target=part, factors=(1.2, 1.2, 1.0))
```

## 命令和权限边界

- 第一次实际写入才开启数据库事务。`doc.transaction` 参与外层命令，内层没有独立保存点。脚本异常、原生编辑失败和受保护的失败标记会阻止整批提交。回滚只涉及图形数据库。外部文件、网络操作及 Python 模块全局状态不会自动恢复。
- 插件入口在注册阶段没有当前文档。只在入口完整执行成功后发布新命令。清单必须包含 `id`、`name`、`version`、整数 `api_version` 1 及位于插件目录内的 `entry`。重复命令、重复 ID、保留名称和越界入口会被拒绝。
- Python 使用隔离初始化、关闭 site 自动导入，当前工作目录不会自动成为模块搜索路径。运行时拥有当前用户的权限，不能作为安全沙箱。脚本在 UI 线程同步运行，耗时脚本会阻塞窗口。只加载本机可信内容。
- 当前没有脚本侧文档打开、关闭、覆盖保存、交互取点、异步任务或递归调度。脚本侧不允许 UNDO 和 REDO。原生界面负责文档切换、保存、另存为和保存副本。
- 运行时 DLL 和 C++ 工作区必须来自同一次构建。解释器只在执行期间绑定宿主回调，交互会话通过标识重新查询图纸对象。
