# 07　二维工程制图与 Python 接口

## 0　模块关系与调用树

标注、文字、块和阵列属于二维业务能力，最终都通过命令或 Python 编辑批次进入同一模型。

```mermaid
flowchart TB
    UI[命令栏/工具栏/属性面板] --> Drafting[二维制图命令]
    Python[cad.draw/cad.ops] --> Drafting
    Drafting --> Session[Session]
    Session --> Model[二维模型与块定义]
    Model --> Canvas[显示与选择]
    Session --> History[事务历史]
```

```text
尺寸/文字/块/镜像/阵列
└─ 命令解析或 cad.ops.execute
   └─ Session::apply
      ├─ 校验实体和图层
      ├─ 提交一个编辑批次
      └─ 更新属性、选择集和录制器
```

## 1　先试一张带标注的图

1. 用 [启动器](../build_tools/start_cad.bat) 新建图纸。按 **Ctrl+Shift+R**，运行 [dimensioned_plate.py](../python/examples/dimensioned_plate.py)。
2. 图中应有 120 × 60 的轮廓、四个 Ø12 孔、三处尺寸和一行中文说明。左下孔是源圆，另外三个是同一命名块的参照。点选孔边检查右侧属性。
3. 在 **块 → 管理与插入块** 搜索“安装孔”，检查参照数为 3。关闭窗口，用 **Ctrl+Z** 一次撤销整板，再按 **Ctrl+Y** 或输入 `REDO` 恢复。
4. 将副本保存为 `.agcad` 并重新打开，检查文字、尺寸、图层、参照数和孔位置。原图保护继续生效。外部图纸需先另存为新的工作图。

![重新打开带尺寸的四孔板，右侧显示图层](assets/plate-reopened.png)

也可以在单独的 Python 控制台中运行第 4 节的代码。要修改示例尺寸，把脚本复制为新文件，再将最后一行改为 `draw_plate(x=20, y=10, w=160, h=90)`。示例为中文说明和孔预留空间，要求 W ≥ 110、H ≥ 55，这个限制仅适用于示例。

## 2　标注与文字

宽屏工具栏的 **制图** 按钮集中提供新工具。窄屏可直接使用 **标注、块、编辑** 菜单。按 **Ctrl+9** 在 CAD 命令栏输入命令。表中的例子可逐条执行，坐标和距离使用当前图形单位，角度使用度。鼠标操作中按 Esc 或右键取消当前预览。

| 工具 | 鼠标操作 | CAD 命令示例 |
| --- | --- | --- |
| 水平尺寸 | 点选两个基准点，再点尺寸线位置 | `DIMLINEAR 0,0 120,0 60,-12` |
| 垂直尺寸 | 点选两个基准点，再点尺寸线位置 | `DIMVERTICAL 120,0 120,60 134,30` |
| 对齐尺寸 | 沿两点的真实方向量取距离，第三点控制尺寸线偏移 | `DIMALIGNED 0,0 30,40 -5,10` |
| 半径、直径 | 先选一个平面圆，再选工具并指定引线方向和位置 | `DIMRADIUS 15,15 21,15 8` 或 `DIMDIAMETER 15,15 21,15 8` |
| 单行文字 | 输入内容、字高和角度，再指定插入点 | `TEXT 37,29 3.5 0 安装板  W120 × H60` |
| 编辑文字 | 选中一条单行文字，打开“标注 → 编辑文字” | `TEXTEDIT 4 0 安装板 B` |

- 圆尺寸完整命令依次接收圆心、圆周点和可选的非负引线长度。只输入命令名时使用选中的圆。线性尺寸的两个测量点不能在测量方向上重合。
- 将标注及定义点保存在 `.agcad` 中。STEP 只交换三维实体。尺寸由指定的定义点确定。当前未建立与轮廓的关联约束，单独编辑轮廓后应检查尺寸。属性中的几何尺寸不包含样式换算或替代文字。
- 默认视口用 Microsoft YaHei UI 绘制文字。只支持单行文字，最多 255 个 UTF-16 代码单元。图纸在其他机器上的显示依赖目标机字体。
- 文字与块的插入点参与 F9 端点捕捉。标注可捕捉测量点。平面新建和编辑限定在零高程、正 Z 法向。

## 3　块、镜像、阵列、延伸和圆角

![块管理窗口提供名称过滤、参照计数、重命名和插入参数](assets/block-manager.png)

| 目标 | 操作 | 命令或注意事项 |
| --- | --- | --- |
| 创建块 | 选中曲线和单行文字，点“块 → 从选集创建块”，输入名称后指定基点 | `BLOCK 安装孔 15,15`。保留原对象，后续插入以基点为局部原点 |
| 插入和管理 | 输入 `BLOCKS`，查找块名，填写统一比例和旋转角，双击块或点击插入按钮，再指定位置 | `INSERT 安装孔 105,15 1 0`。比例为正数，角度逆时针为正 |
| 重命名和删除 | 在块表选中定义并点击相应按钮 | `RENAMEBLOCK 安装孔 定位孔`、`DELETEBLOCK 定位孔`。计数只含模型空间直接参照，有参照的块不能删除 |
| 镜像 | 选择曲线或普通块参照，点“编辑 → 镜像”，依次指定镜像轴两点 | `MIRROR 60,0 60,60`。保留原件，复制到镜像位置 |
| 矩形阵列 | 选择源对象，输入行数、列数、X 列间距、Y 行间距 | `ARRAY 2 3 40 30`。含原件共 6 个位置，负间距反向排列 |
| 环形阵列 | 选对象，在窗口设数量和填充角，再指定中心 | `ARRAYPOLAR 60,30 6 360`。整周不重复起点，非整周包含两端。副本随阵列旋转 |
| 延伸 | 先选一条或多条边界，输入 `EXTEND`，点待延伸直线靠近目标的那一端 | 沿该端寻找最近的有效交点。边界支持有限直线、圆、圆弧和无凸度、无宽度的直段多段线 |
| 圆角 | 输入 `FILLET`，再输入半径并回车。依次点击两条直线需要保留的一侧 | 正半径生成与两线相切的圆弧，弧使用第一条线的图层。半径 0 形成尖角。平行线、半径过大或点在交点上会被拒绝 |

两种阵列都生成独立副本。单次最多新增 10,000 个对象，避免在界面线程意外创建超大阵列。镜像不直接处理标注和文字。延伸目标限直线，圆角限两条独立直线，矩形和多段线的顶点圆角暂未提供。

块管理面向本地静态命名块。布局、匿名块、外部参照和动态块不在块管理列表中。含属性定义的块不开放插入，带属性的参照不开放编辑。包含空格的块名可通过管理窗口或 Python 操作。原生命令中的块名按单个词解析。

## 4　Python 接口

按 **Ctrl+Shift+P**，选多行编辑器，粘贴后按 **Ctrl+Enter**。建议在新图运行。

```python
import cad

doc = cad.context.active_document
with doc.transaction("延伸后做圆角"):
    a = cad.draw.line((0, 0), (40, 0))
    b = cad.draw.line((60, -10), (60, 40))
    cad.ops.execute("EXTEND", target=a, boundaries=[b], pick=(39, 0))
    cad.ops.execute("FILLET", first=a, pick1=(20, 0),
                    second=b, pick2=(60, 15), radius=6)
    cad.draw.dim_linear((0, 0), (60, 0), (30, -15))
    note = cad.draw.text((8, 15), "安装座", height=3.5)
    note.set_text("安装座 R6")
cad.ops.execute("ZOOM_EXTENTS")
```

| 接口 | 说明 |
| --- | --- |
| `cad.draw.text(position, text, height=3.5, rotation=0, layer="0")` | 返回单行文字。可读 `text`、`position`、`height`、`rotation`。用 `set_text(text, height=..., rotation=...)` 原位编辑 |
| `cad.draw.dim_linear(first, second, location, angle=0)`、`dim_aligned(first, second, location)` | 线性尺寸的角度 0 为水平，90 为垂直。用 `measurement` 读取平面几何尺寸 |
| `cad.draw.dim_radius(center, chord, leader=0)`、`dim_diameter(center, chord, leader=0)` | 圆心和圆周点决定几何尺寸。所有标注绘制接口可传 `layer` |
| `doc.blocks.define(name, base, entities)`、`doc.blocks.insert(name, position, scale=1, rotation=0, layer="0")` | 省略成员时使用当前选择集。插入返回块参照，可读 `block_name`、`position`、`scale`、`rotation` |
| `doc.blocks.get(name)`、`list(doc.blocks)`、`rename(name, new_name)`、`delete(name)` | 块信息包含名称、模型直接参照数和属性定义标志 |
| `cad.ops.execute("MIRROR", entities=[a], first=(0, 0), second=(0, 1))` | 返回新增参照或曲线 |
| `cad.ops.execute("ARRAY", entities=[a], rows=2, columns=3, dx=40, dy=20)` | 结果 `entities` 只含新增项 |
| `cad.ops.execute("ARRAYPOLAR", entities=[a], center=(0, 0), count=6, angle=360)` | 角度可为负，省略时为 360° |

## 5　录制与验证

- 模板仍只提取 **插入点 X、插入点 Y、长度（W）、高度（H）**。脚本字段保持 `insert_x`、`insert_y`、`length`、`height`。有轮廓时标注线位置和说明文字不改变尺寸范围，圆半径和字高固定。普通文字内容是常量，例如录下的“W120”不会随 W 自动改写。
- 支持回放文字、新建尺寸、镜像、阵列和块创建及插入。创建块要从绘制块成员开始录制，重放时不能与已有块同名。仅录制插入时目标图需已有对应定义。使用块、镜像、旋转、环形阵列或弧段时只提供插入点平移。
- 延伸和圆角回放采用实际修改的直线端点和新建圆弧，不在另一张图上重新求交。块重命名与删除、偏移、修剪等无法安全转写的步骤会阻止导出，应撤销该步或分段录制。
- C++ 几何计划由 `coding/commands/src/drafting.cpp` 生成，在 [editing.cpp](../coding/occt/editing.cpp) 中处理编辑，在 [viewport.cpp](../coding/occt/viewport.cpp) 中投影显示。宿主与 Python 共用事务及图层检查。绑定维护见[开发指南](01_工程结构与OCCT开发指南.md)。

### 工程重开验证

运行第 1 节示例后，保存副本并重新打开。在块管理窗口核对“安装孔”的基点与参照计数，再插入一个新参照检查定义是否完整。工程写入后会重读文件，对比块成员、图层、可见性和模型空间几何。详见[文档校验](../coding/occt/document.cpp)和[工程测试](../coding/occt/tests/project_test.cpp)。
