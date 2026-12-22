# 04　二维绘图、编辑与 Python 接口

Agent-CAD · Windows x64 · Qt 5 · 默认使用 Open CASCADE

## 0　模块关系与调用树

二维命令和 Python API 共用同一个 Session 编辑入口，只有交互方式不同。

```mermaid
flowchart LR
    Command[CAD 命令] --> Session[Session]
    Python[Python cad.draw/cad.ops] --> Bridge[pybind11 回调]
    Bridge --> Session
    Session --> Core[二维编辑模型]
    Core --> View[Canvas 与捕捉索引]
    Session --> History[撤销/重做]
```

```text
LINE/CIRCLE/PLINE 或 Python 绘图
└─ Canvas::execute / ScriptController::execute
   └─ Session::runCommand
      ├─ 参数和图层校验
      ├─ core::Edit 批次
      ├─ 提交或回滚
      └─ Canvas::refresh
```

## 1　先画一块带长圆孔的安装板

双击工程下的 `build_tools/start_cad.bat`，新建空白图，按 Ctrl+Shift+R 运行 `python/examples/drafting_tools.py`。宿主内置 CPython 和 `cad` 模块。直接用普通 Python 解释器运行脚本会缺少 `_cad_native`。

运行后应看到 160 × 90 的板轮廓、内偏移 4 的第二条轮廓、四个半径为 5 的安装孔和一个长圆孔。长圆孔两端的圆弧作为修剪边界，轴线中间被剪去。新图共 16 个实体，含默认层在内共 4 层。按 Ctrl+Z 撤销整次绘制，再按 Ctrl+Y 重做。脚本不自动保存。需要保留时请另存为新的 `.agcad` 工程。

## 2　从工具栏绘图

菜单、工具栏和命令行都作用于当前文档。单独输入命令名会进入逐点交互。可以先用鼠标点起点，再在命令行输入精确坐标。下表的整行命令也可以直接执行。坐标使用图形单位，数字之间用英文逗号，点与点之间用空格。

| 工具 | 如何操作 | 整行命令示例 |
| --- | --- | --- |
| 多段线 | 逐点绘制。Enter 完成开放折线，输入 C 闭合。开启捕捉后也可点回首点闭合。输入 U 或在画布上按退格键撤回上一个顶点 | `PLINE 0,0 50,0 40,25 C` |
| 圆弧 | 依次给起点、弧上经过点和终点。经过点决定走哪一侧，三点不能共线 | `ARC 30,30 50,50 70,30` |
| 矩形 | 指定两个对角点。写入一条闭合轻量多段线，可以整件选择 | `RECTANG 0,0 100,60` |
| 直线 | 指定起点和终点 | `LINE 0,0 100,0` |
| 圆 | 指定圆心，再点圆周或输入半径 | `CIRCLE 50,30 15` |

绘制期间 Esc、右键或切换文档会取消未提交的预览。多段线开放至少两点，闭合至少三点。整行命令和 Python 传入闭合顶点时，末尾无需重复第一点。`POLYLINE` 是 `PLINE` 的别名，`RECT` 和 `RECTANGLE` 都可代替 `RECTANG`。

## 3　先选择，再编辑

在 **二维绘图** 中，选中图元后拖动轮廓可在 XY 平面移动。拖动中按 **Esc** 取消。框选请从空白处开始。

鼠标点选或拖框选取，Shift 加选，Ctrl 移除。左向右拖框要求对象完全落入，右向左拖框也选中与框相交的对象。编辑按钮随当前选择启用。

| 工具 | 鼠标和键盘操作 | 可直接执行的命令 |
| --- | --- | --- |
| 复制 | 选择一组对象，点“复制”，指定基点和基点的新位置。原对象保留 | `COPY 100,0` 向右复制 100 |
| 旋转 | 指定基点，再输入角度或点选方向。以 X 正向为 0°，逆时针为正 | `ROTATE 0,0 90` 绕原点逆时针旋转 90° |
| 偏移 | 只选一条曲线，点“偏移”，输入正距离并回车，移动鼠标看绿色虚线，点击需要的一侧 | `OFFSET 4 50,10` 向点 (50,10) 所在一侧偏移 4 |
| 修剪 | 先选一条或多条切割边界，点“修剪”，将鼠标移到另一条目标曲线上。绿色保留，红色删除，点击确认 | `TRIM 6C 50,0` 剪去目标句柄 6C 上靠近 (50,0) 的一段 |

- 复制与旋转可混选直线、圆、圆弧和支持的多段线，保持原图层，整组选集形成一步撤销。复制图元和“保存副本”是两个不同的操作。
- 直接输入 `OFFSET 4` 会立即生成结果。省略侧点时，有向线和多段线的右侧为正，圆和圆弧增加半径为正。反向使用负值。交互选侧时单独输入 `OFFSET` 再按提示操作。
- 修剪仅使用有限曲线的实际交点。点在交点上、只有相切一点的闭合目标或没有足够交点时不提交。闭合曲线至少需要两个不同的交点。放大视图可避免拾取范围内同时命中多个目标。
- 修剪的第一条保留段沿用原句柄，其余段获得新句柄。修剪圆后实体类型可能变成圆弧。示例中的 6C 仅为占位值，应使用属性面板中目标的十六进制句柄。鼠标操作无需查询句柄。

### 手动检验中间修剪

1. 新建图纸，依次执行 `LINE 0,0 100,0`、`LINE 30,-15 30,15`、`LINE 70,-15 70,15`、`ZOOM_EXTENTS`。
2. 点第一条竖线，按 Shift 再点第二条竖线。选择集应有两个对象。
3. 点“修剪”，悬停在水平线中间。确认中间呈红色，左右呈绿色。先按 Esc 检查原图仍完整，再重新修剪并点击中段。
4. 水平线应剩下 0 到 30 和 70 到 100 两段。撤销一次恢复整线。

## 4　正交与对象捕捉

- F7 切换栅格。F8 切换正交。F9 切换对象捕捉。状态栏按钮显示当前状态，正常退出时保存设置。
- 正交将鼠标位置限制到距基点较近的水平或垂直方向。多段线按最新顶点重新定基点。矩形需要两个方向的尺寸，三点圆弧需要经过点，两者不套用正交。
- 精确键盘输入保持原值。鼠标命中对象捕捉时优先取实际几何点，再考虑正交。偏移侧点和修剪拾取点保留原始位置。
- 桌面拾取半径为 10 个逻辑像素，按当前缩放和 DPI 换算。隐藏、冻结及不支持的空间几何不参与捕捉，可见的锁定层可以捕捉，也可作为只读修剪边界。

| 标记 | Python 的 kind | 对应几何 |
| --- | --- | --- |
| 端点 | `endpoint` | 线段和圆弧端点、多段线顶点 |
| 交点 | `intersection` | 线段、圆和圆弧范围内的真实交点 |
| 圆心 | `center` | 圆或圆弧的中心 |
| 中点 | `midpoint` | 直线、各直线段、圆弧的中点 |
| 象限点 | `quadrant` | 圆或圆弧上位于水平、垂直半径方向的点 |
| 垂足 | `perpendicular` | 有基点时，落在有限线段或圆形曲线实际范围上的垂点 |

按离光标最近的有效点选取，同距离按表中顺序优先。

## 5　Python 开发

以下代码可保存为 UTF-8 的 `.py` 文件，在空白文档中运行。它创建矩形和两条修剪边界，使用返回的实体继续下一次编辑。

```python
import cad

doc = cad.context.active_document
do = cad.ops.execute
with doc.transaction("轮廓和切口"):
    doc.layers.ensure("零件")
    frame = cad.draw.rectangle((0, 0), (100, 60), layer="零件")
    inner = do("OFFSET", entities=[frame], distance=3, side=(50, 5)).entity
    arc = cad.draw.arc((30, 30), (50, 50), (70, 30), layer="零件")
    edge = cad.draw.polyline([(30, 8), (30, 22), (35, 22)], layer="零件")
    other = do("COPY", entities=[edge], delta=(40, 0)).entity
    do("ROTATE", entities=[other], base=(70, 15), angle=180)
    end = cad.snap.orthogonal((10, 15), (90, 18))
    line = cad.draw.line((10, 15), end, layer="零件")
    kept = do("TRIM", target=line, cutters=[edge, other], pick=(50, 15))
    print(frame.closed, len(inner.points), arc.sweep_angle, kept.changed_count)
    hit = cad.snap.nearest((50, 50.01), tolerance=0.1, base=(50, 10))
    if hit is not None:
        print(hit.kind, hit.point)

do("ZOOM_EXTENTS")
```

| 入口 | 约定 |
| --- | --- |
| `cad.draw.polyline(points, closed=False, layer="0")` | 直线段组成的轻量多段线。返回类型名为 `POLYLINE` 的实体 |
| `cad.draw.rectangle(first, opposite, layer="0")` | 返回有四个顶点的闭合多段线 |
| `cad.draw.arc(start, through, end, layer="0")` | 三点圆弧。正 Z 方向按逆时针存储，输入为顺时针时读回的起终点会互换，几何仍经过指定三点 |
| `cad.ops.execute("PLINE", points=..., closed=True)` | ARC、RECTANG 等绘图命令也接受对应绘图函数的同名参数 |
| `cad.ops.execute("COPY", entities=..., delta=...)` | 接受位移向量。复制、旋转和偏移省略 entities 时使用脚本入口选集 |
| `cad.ops.execute("ROTATE", entities=..., base=..., angle=...)` | 角度单位为度。旋转修改已有对象 |
| `cad.ops.execute("OFFSET", entities=[curve], distance=..., side=...)` | 侧点可省略。每次处理一条源曲线，保留源对象 |
| `cad.ops.execute("TRIM", target=..., cutters=..., pick=...)` | 一次处理一个目标，省略 cutters 时使用脚本入口选集作为边界 |
| `cad.snap.nearest(point, tolerance, base=None)` | 使用图形单位查询当前模型。可读取同一事务刚生成的实体。没有命中返回 None |
| `cad.snap.orthogonal(base, point)` | 返回约束后的二维点。两项捕捉 API 可独立于 UI 开关计算，不改变用户设置 |

新绘图和编辑命令返回 `status`、`changed_count`、`entity`、`entities`。其中 `entities` 是结果实体元组，`entity` 是首个结果，无结果时为 None。修剪以保留段数量计数。圆弧可读圆心、半径、起终点、`start_angle` 和 `sweep_angle`，多段线可读 `points`、`points3d`、`closed` 和 `bulges`。新增几何属性只读，直接赋值修改端点仅支持直线，直接修改圆心和半径仅支持圆。

## 6　实现范围与排查

- 限于模型空间的正 Z 法向、零高程、无厚度二维几何。多段线仅支持无宽度、无凸度的直线段。块内子实体、样条曲线、曲面和三维实体不参与本批编辑。脚本侧保持同步，选择集在脚本入口获取，对象代理在命令结束后失效。
- [二维交互](../coding/app/drawing/canvas_drafting.cpp)管理逐点输入。[指针事件](../coding/app/drawing/canvas_pointer.cpp)处理拾取、拖动和取消。`coding/core/src/snap_index.cpp` 提供桌面和 Python 共用的世界坐标捕捉。界面预览与实际偏移、修剪都使用 [曲线运算](../coding/occt/curves.cpp) 的计算。预览不提交编辑，确认时重新验证。
- `coding/commands/src/session.cpp` 管理选集与撤销。脚本经 `coding/python/engine.cpp`、`coding/app/scripting/script_controller.cpp` 调用同一会话。脚本失败时整组文档编辑回滚，外部文件操作不在回滚范围内。
- [构建与回归](01_工程结构与OCCT开发指南.md)覆盖捕捉、工程读写、桌面交互和 Python 事务。

## 7　检查预览与提交是否一致

1. 画一个圆，选取圆心作为向内偏移的方向点。观察预览并按 Esc 取消，检查对象数和撤销状态。
2. 重复偏移并确认。检查半径与预览一致，撤销一次应只移除新增的圆。
3. 用穿过圆的直线作为修剪边界。修剪后选中保留段，核对属性面板和 Python 的 `entity.type` 均为 `ARC`。
4. 另存 `.agcad` 并重开，核对圆弧的圆心、半径和扫角。自动化覆盖见[曲线与文档测试](../coding/occt/tests/document_test.cpp)、[视口测试](../coding/occt/tests/viewport_test.cpp)和[脚本测试](../coding/app/tests/python_cases.cpp)。
