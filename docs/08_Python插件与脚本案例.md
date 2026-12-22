# 08　Python 插件与脚本案例

第一次使用建议从 **法兰 → 中心线 → 孔位表** 开始。三条命令分别负责生成零件、处理选集和输出数据。运行前新建空白图，随时可以用 **Ctrl+Z** 撤销最近一次写入。

## 0　模块关系与调用树

脚本是一次性业务自动化，插件是带清单、状态和命令入口的可管理扩展。二者都在 Python 宿主事务中运行。

```mermaid
flowchart LR
    PluginManager[插件管理器] --> Controller[ScriptController]
    Controller --> Host[python/cad/_host.py]
    Host --> Registry[统一操作注册表]
    Host --> Plugin[python/plugins]
    Plugin --> SDK[cad SDK]
    SDK --> Session[宿主事务]
```

```text
加载插件
└─ PluginManager
   └─ ScriptController::manage(load)
      └─ _host._load
         ├─ runpy 执行入口
         ├─ pending 收集命令/操作
         ├─ 原子发布注册表
         └─ 失败时清理本批注册
```

## 1　运行入口

用 [启动器](../build_tools/start_cad.bat) 打开 Agent-CAD。案例只依赖宿主提供的 `cad` 和 Python 标准库。请在宿主里运行，普通 Python 终端无法访问当前图纸。

| 要做什么 | 操作 | 到哪里看结果 |
| --- | --- | --- |
| 执行脚本 | 按 **Ctrl+Shift+R**，在 [python/examples](../python/examples) 中选一个 `.py` | 当前图纸和独立的 Python 控制台 |
| 使用插件 | 点 **Python → 插件 → 加载清单**，选择 [python/plugins](../python/plugins) 中对应目录下的 `plugin.json`。每个插件加载一次，关闭管理窗口 | 按 **Ctrl+9**，在底部 CAD 命令栏键入命令名，回车。带参数的命令会弹窗 |
| 修改插件 | 先复制整个插件目录作为自己的版本，修改清单中的 `id`、名称和入口中的命令名，再加载新清单 | 对同一个已加载版本，修改入口后在管理器中停用再启用 |
| 定位结果 | 在图纸中按 **F3** 全图。需要局部查看时滚轮缩放 | 右侧图层和属性面板显示当前图形信息 |

插件只在本次进程中注册。选择插件清单时先确认代码可信。录制器发布的 `PLATE4` 保留 X、Y、长度（W）、高度（H）四个参数。下面的手写插件可按业务单独声明参数。

## 2　用法兰做一张孔位表

加载 [法兰清单](../python/plugins/flange/plugin.json) 与 [孔工具清单](../python/plugins/hole_tools/plugin.json)。两个插件可以同时启用。

1. 输入 `FLANGE`，保留默认值并点“执行命令”。应看到外径 160、内径 64 的法兰。8 个 Ø14 孔均布在直径 120 的分度圆上。
2. 从左向右框住整张法兰。输入 `CENTERMARKS`，将**筛选孔径改成 14**，越过圆边长度保留 2。应增加 16 条中心线。相同选集和参数再次运行应显示新增 0 条。
3. 保持选集。若选集已清空，重新框选法兰。输入 `HOLETABLE`，**这次也填 14**。表格左上角保留 (110, 80)，字高 3.5。右侧应有 8 条数据。首行圆心约为 (−22.961, 55.433)。
4. 按一次 **Ctrl+Z** 只撤销表格，再按一次撤销中心线。按 **Ctrl+Y** 两次恢复。可用“保存副本”输出 `.agcad` 工程，重新打开确认表格和圆仍可单独选择。

![法兰、中心线与孔位表，取自宿主实际画布](assets/example-flange.png)

### 参数怎么改

![FLANGE 的参数窗口](assets/example-flange-parameters.png)

| 命令与源码 | 输入和检查 |
| --- | --- |
| [FLANGE](../python/plugins/flange/main.py) | 圆心 X、Y 和所有长度均按图形单位。首孔角从正 X 轴逆时针计算，单位为度。孔数限 3 至 64 的整数。插件检查内孔、外缘和相邻孔之间有间隙 |
| [CENTERMARKS](../python/plugins/hole_tools/main.py) | 最多 250 个匹配圆。同心圆按本次最大半径画一组十字。只跳过“孔中心线”层端点完全一致的线，正反方向都能识别。改变伸出长度前可先撤销旧标记 |
| [HOLETABLE](../python/plugins/hole_tools/main.py) | 最多 64 个匹配圆。列出本图十六进制句柄、绝对 X、绝对 Y 和直径。显示三位小数，先按显示的 Y 降序，再按 X 升序。同心圆分别列出 |

两个孔命令都只检查当前选择集中的二维圆，按直径比较时允许 0.0000001 个图形单位的浮点误差。**筛选值 0 会取所有选中的二维圆**，整张法兰将得到 10 个圆，包含外缘和内孔。插件不会自动判断圆的加工用途，也不会展开块中的圆。

要从表格反查孔的位置，可在当前图的 Python 控制台单行输入 `cad.context.active_document.entity(0x6C).center`。这里假设表格中显示 `#6C`，请换成本图实际句柄。

想试第二种规格，可以另开一张空白图，设置圆心 (30, −10)、6 孔、首孔角 90°，其余值保持默认。首个圆心应在 (30, 50)。将孔数改成 32，默认孔径会导致相邻孔重叠，命令应拒绝写图。

## 3　从阶梯轴到带标题栏的图纸

1. 新建图纸，按 **Ctrl+Shift+R** 运行 [stepped_shaft.py](../python/examples/stepped_shaft.py)。五个轴段总长 186、最大直径 52。主视图带两端倒角、分段尺寸和总长，右侧绘制从左端看到的轮廓。
2. 在同一张图运行 [sheet_frame.py](../python/examples/sheet_frame.py)，增加 420 × 297 横向图框、分区、图号和版本。再次运行会叠画，修改标题前可先撤销图框。
3. 要换图号，把脚本复制到自己的目录，将末尾的 `draw_sheet()` 改为 `draw_sheet(title="传动轴", number="M-017", revision="B")` 再运行。要调整轴段，修改 `sections` 中的长度和半径，检查端视图、尺寸和图框位置。

![阶梯轴、左端视图和横向图框](assets/example-shaft.png)

图框和标题栏都在模型空间，比例为静态文字。脚本不配置布局、打印机或出图比例。图中尺寸使用原生标注，直径说明使用单行文字。轮廓改变后请重新核对尺寸与说明。

## 4　办公室家具清点与编号

新建图纸，运行 [office_plan.py](../python/examples/office_plan.py)。平面图以毫米为图形单位，外轮廓 10800 × 6600，包含墙体、门扇、开启圆弧、窗、房间名称和家具。脚本用矩形阵列布置四个工位，转动六把会议椅。发现同名块时会新建带后缀的定义，保留已有块。

加载 [块工具清单](../python/plugins/block_tools/plugin.json)，可对照 [两个命令的源码](../python/plugins/block_tools/main.py) 练习读写选集。

| 操作 | 预期结果 |
| --- | --- |
| 在画布按 Esc 清空选集，输入 `BLOCKCOUNT` | 按块名和图层列出“办公工位”4 套、“会议椅”6 把。会议桌是矩形，不计入块数 |
| 仅选中左上方的一个工位，再输入 `BLOCKCOUNT` | 当前选集只含 1 个直接参照。选中墙线时不会自动改为统计全图 |
| 框选整张图，输入 `BLOCKTAG`，使用默认值 | 插入点从上到下、同一高度从左到右编号 B01 至 B10。墙、门窗和房间名称均跳过 |
| 重复编号 | 遇到已有编号或相同的编号插入点时拒绝整批操作。可先撤销上次编号，再设置新的起始值、字高或偏移 |

![四个办公工位和六把会议椅的编号](assets/example-tagged.png)

`BLOCKTAG` 一次最多标注 200 个二维直接块参照，起止编号均须在 1 到 9999 之间。默认字高 125，文字相对参照插入点偏移 (−140, 470)。用在小零件图时需要相应减小字高和偏移。只检查“块编号”层的编号和插入点冲突，文字边界仍需目视核对。

## 5　从一个柱子生成整片轴网

加载 [柱网清单](../python/plugins/column_grid/plugin.json)，在另一张空白图输入 `COLUMNGRID`。对照 [柱网源码](../python/plugins/column_grid/main.py) 查看首柱和阵列的关系。

| 参数 | 默认值 | 含义 |
| --- | --- | --- |
| X、Y | 0、0 | 左下第一根柱子的中心 |
| 列数、行数 | 5、4 | 轴线的数量，均为 2 至 12 的整数，包含首列与首行 |
| X、Y 间距 | 6000、4500 | 相邻轴线的距离。默认跨度为 24000 × 13500 |
| 柱宽（W）、柱高（H） | 600、500 | 平面图中矩形柱沿 X 和 Y 的边长，均须小于对应间距 |

![五列四行共二十根矩形柱，带数字和字母轴号](assets/example-grid.png)

可将列数改为 3、行数改为 2，生成 6 根柱。柱轮廓为独立闭合多段线。只选中这 6 个轮廓运行下一节的长度脚本，保留默认柱宽和柱高时总周长应为 `13200.000`。

## 6　只读检查现有图纸

[长度统计](../python/examples/curve_lengths.py) 和 [几何预检](../python/examples/check_geometry.py) 优先读取选择集。没有选集时扫描模型空间的直接实体，包括隐藏层上的对象。两者只在 Python 控制台输出，不新增撤销记录。按 **Ctrl+Shift+P** 可重新打开控制台。

- **长度统计**按图层汇总二维直线、圆周、圆弧和直段多段线。闭合边只计一次。辅助线和重叠几何都会计长。块内部、宽多段线、带凸度的多段线及非平面几何不参与求和，输出中列出跳过数。
- **几何预检**只检查同层、坐标完全一致的二维直线和圆，反向线也能识别。短线阈值为 0.1 个图形单位。最多输出前 30 条明细，汇总覆盖全部结果。检查结果含本图十六进制句柄，脚本不删除任何对象。

可在空白图的 Python 多行编辑器粘贴下面的代码，按 **Ctrl+Enter** 运行，接着依次运行两个脚本。

```python
import cad

with cad.context.active_document.transaction("检查样本"):
    cad.draw.line((0, 0), (3, 4))
    cad.draw.line((3, 4), (0, 0))
    cad.draw.line((5, 0), (5.05, 0))
    cad.draw.rectangle((6, 0), (9, 4))
cad.ops.execute("ZOOM_EXTENTS")
```

总长度应为 `24.050`，其中两条线各长 5，短线长 0.05，矩形周长为 14。预检应找到 1 个多余重合对象和 1 条短线。按一次 **Ctrl+Z** 能撤销创建样本的整段代码。

## 7　继续阅读已有案例

| 场景 | 脚本或清单 | 值得看的接口 |
| --- | --- | --- |
| 三维实体检查 | [inspect_solids_3d.py](../python/examples/inspect_solids_3d.py) | 选一个或两个三维实体，核对拓扑、表面积、体积和质心。选两个时另输出间距 |
| 三维四孔板 | [mounting_plate_3d.py](../python/examples/mounting_plate_3d.py) | `cad.draw.extrude`、`cad.draw.cylinder`、`SUBTRACT` 和 `VISO`，见[建模与验收](10_三维实体建模与Python接口.md) |
| 孔位检查与修正 | [assistant_holes.py](../python/examples/assistant_holes.py) | 空白图运行，按 Ctrl+Shift+I 打开[助手](../docs/09_CAD内置AI助手与知识库.md)，选择 EX-FLANGE-08，预览或确认修正两孔并更新旧表 |
| 打印图纸信息 | [inspect_current.py](../python/examples/inspect_current.py) | `doc.layers`、`doc.model_space`、`cad.context.selection` |
| 圆批量归层或改半径 | [MOVE_HOLES](../python/plugins/holes/plugin.json)、[resize_holes.py](../python/examples/resize_holes.py) | `CHPROP`、`RADIUS`、批量操作和撤销 |
| 轮廓和长圆孔 | [PLATE](../python/plugins/plate/plugin.json)、[drafting_tools.py](../python/examples/drafting_tools.py) | 偏移、复制、旋转、修剪与捕捉 |
| 原生标注和块 | [dimensioned_plate.py](../python/examples/dimensioned_plate.py) | `doc.blocks.define` 保留源圆，其余三个孔用块参照 |
| 从录制到参数化命令 | [recorded_plate.py](../python/examples/recorded_plate.py)、[PLATE4](../python/plugins/recording_PLATE4/plugin.json) | 同一绘制函数的文件入口和命令入口 |

## 8　使用边界与回归测试

- 每个绘制案例只修改当前图纸。取消参数框不执行插件，异常会回滚本次图形修改。目标层锁定、隐藏或冻结时，新案例停止写入。脚本不会自动保存或发送图纸。
- 孔位表、中心线与块编号都是独立几何或文字，源对象移动、改径或删除后不会自动更新。助手可按明确选择的同一组孔更新结构完整的单张孔位表。表格内句柄仅用于核对当前图纸。实际出图前请复核尺寸、文字位置和单位。
- 新图中重复运行绘制脚本或 `FLANGE`、`COLUMNGRID`、`HOLETABLE` 会继续添加图元。需要改变参数时，先撤销旧结果或换一张新图。
- [集成测试源码](../coding/app/tests/examples_test.cpp) 直接加载案例文件和清单。`PythonExamples.*` 覆盖参数对话框、多命令插件的停用和重新启用、混合选集、错误回滚、撤销、工程保存重开和图形比对。常规窗口和 150% 缩放都运行这些用例。
- 继续开发可参考 [宿主内 Python 开发](../python/README.md) 和 [API 类型提示](../python/cad/__init__.pyi)。新增命令时在函数内读取 `cad.context`，避免在插件全局保存文档和实体代理。
