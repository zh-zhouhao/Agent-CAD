# 10　从二维轮廓到三维实体

本章使用同一张 DWG 的模型空间。先从二维封闭轮廓拉伸，再用三维实体切孔。实体写入 ODA 图形数据库，命令栏、三维菜单、Python 和录制器共用编辑事务。

> 三维功能处于技术预览阶段。请使用空白图或图纸副本。实际可用的建模、消隐和质量属性取决于本机 ODA 组件与授权。

## 1　先做一个通孔

1. 新建空白图，按 **Ctrl+9** 打开 CAD 命令栏。输入 `BOX 0,0,0 120 80 10`，创建一块长 120、宽 80、厚 10 的板。新实体会被选中。
2. 输入 `CYLINDER 30,40,-1 6 12`，以底面圆心 (30, 40, −1) 建立半径为 6 的圆柱。它覆盖 Z = −1 到 11，超过板的上下表面。
3. 圆柱已选中，按住 **Shift** 再点板的外边线。先输入 `INTERFERE` 确认存在重叠体积。打开 **三维 → 差集 / 切孔**，在主体列表中选尺寸为 **120 × 80 × 10** 的板，核对图层和句柄后执行。
4. 输入 `VTOP` 查看孔口，再输入 `VISO`、`HIDE` 从等轴测方向检查。用 **Shift + 中键** 拖动环绕，滚轮缩放，中键平移，**F3** 显示全图。
5. **Ctrl+Z** 撤销差集，检查板和圆柱是否恢复。**Ctrl+Y** 重做。用 **保存副本** 写入新文件，重开后确认还能选择和编辑该实体。

**主体的选择决定切割方向。** 成功后保留主体的图层和句柄，移除工具体。需要重复使用刀具时先复制。差集和交集会先检查体积干涉，未相交时保留两个对象。若内核报告错误或结果为空，本次建模失败并回滚。

## 2　命令与坐标

坐标为世界坐标，使用图形单位。省略 Z 时取 0。基本体的尺寸和半径至少为 `0.000001`，拉伸高度按绝对值检查。只输入建模命令名可以打开参数窗口。

| 操作 | CAD 命令示例 | 约定 |
| --- | --- | --- |
| 长方体 | `BOX 10,20,5 100 60 8` | 最小角点、沿 +X 的长度、沿 +Y 的宽度、沿 +Z 的高度 |
| 圆柱体 | `CYLINDER 20,30,-1 4 10` | 底面圆心、半径、沿 +Z 的高度 |
| 球体 | `SPHERE 50,20,10 8` | 球心、半径 |
| 拉伸 | `EXTRUDE -12` | 先选一个圆或闭合直段多段线，负值沿 −Z，保留原轮廓 |
| 移动、复制 | `MOVE 0,0,20`、`COPY 30,0,-10` | 位移为相对量。带 Z 位移时选三维实体 |
| 绕轴旋转 | `ROTATE3D 0,0,0 1,0,0 90` | 选一个三维实体。轴起点、终点及角度，正角遵循右手定则。例中 +Y 转向 +Z |
| 干涉检查 | `INTERFERE` | 先选两个不同的实体，读取是否有体积重叠，保留两者和选集 |
| 并集 | `UNION A1 B2` | 合并两个实体 |
| 差集 | `SUBTRACT A1 B2` | 从 A1 中扣除 B2 |
| 交集 | `INTERSECT A1 B2` | 只保留两个实体的重叠部分 |

表内 `A1`、`B2` 是十六进制句柄示例，请替换为当前图纸的实际句柄。使用菜单时先选两个实体，窗口要求明确指定保留的主体。不会按句柄大小推断先后。

拉伸轮廓位于世界 XY 平面，Z 为 0，法向沿 +Z，不含厚度、宽度、凸度或自交。先用 `RECT 0,0 120,80` 创建矩形，选中它再输入 `EXTRUDE 10`。需要倾斜零件时可在拉伸后使用 `ROTATE3D`。

## 3　观察与选择

<img src="assets/view-cube.png" width="144" alt="等轴测方向立方体，右面已高亮">

上图由独立 Qt 导航控件测试绘制。浅蓝色高亮为鼠标指向的面。单击“右”即可切换右视图。

| 要做什么 | 操作 |
| --- | --- |
| 等轴测、俯视 | `VISO` 或 **Ctrl+Alt+I**，`VTOP` 或 **Ctrl+Alt+T** |
| 正视、后视 | `VFRONT` 从 −Y 看向原点，`VBACK` 从 +Y 看向原点 |
| 右视、左视、仰视 | `VRIGHT`、`VLEFT`、`VBOTTOM` |
| 线框、消隐 | `WIREFRAME`、`HIDE` |
| 转动视角 | 选择工具下按住 **Shift + 中键** 拖动。切换视角不产生实体编辑记录 |
| 方向立方体 | 点击右上角可见面或下方按钮。画布过小、二维工具正在取点时自动隐藏 |
| 查看尺寸 | 点选实体，虚线框标记世界轴对齐包围盒。旋转后包围盒尺寸可能改变 |

新建空白图保持俯视。打开含可见三维实体的图纸默认从等轴测方向观察。二维交互绘图会回到 XY 平面，正交和对象捕捉仍按二维工作。方向立方体和左下角 XYZ 方向标记仅供导航，保存时不会写入图纸。

## 4　用 Python 生成零件

按 **Ctrl+Shift+P** 打开独立 Python 控制台。在多行编辑区粘贴以下代码，再按 **Ctrl+Enter**。

```python
import cad

doc = cad.context.active_document
with doc.transaction("单孔板"):
    doc.layers.ensure("零件")
    plate = cad.draw.box((0, 0, 0), 120, 80, 10, layer="零件")
    tool = cad.draw.cylinder((30, 40, -1), 6, 12, layer="零件")
    cad.ops.execute("SUBTRACT", target=plate, tool=tool)
    print(plate.type, plate.bounds3d, plate.volume)

cad.ops.execute("VISO")
```

- `cad.draw.sphere(center, radius, layer="0")` 和 `cad.draw.extrude(profile, height, layer="0")` 返回实体对象。所有基本体支持 `layer` 参数。
- `cad.ops.execute("ROTATE3D", target=plate, first=(0,0,0), second=(1,0,0), angle=90)` 绕 X 轴旋转。将这行放在上面的事务内即可把旋转和切孔一起撤销。
- 布尔命令统一接收 `target` 和 `tool`，成功后使用 `target` 继续编辑。工具体已经删除，不能继续使用它的对象代理。
- `entity.type` 为 `"3DSOLID"`，`entity.bounds3d` 为最小、最大角点组成的一对三元组，`entity.volume` 单位为图形单位的三次方。读取不到的属性返回 `None`。体积缺失时不能用包围盒体积替代。
- 字符串命令 `VISO` 等七个标准视角均可通过 `cad.ops.execute` 调用。脚本执行成功后才应用所请求的视角。

### 只读检查两个实体

选中两个可见的三维实体，输入 `INTERFERE`，也可点击 **三维 → 干涉检查**。命令历史中显示两个句柄和检查结果。这个操作不会生成交集实体或创建撤销记录，锁定层上的可见实体也能参与检查。

同一项查询可以在 Python 控制台中完成。先选中两件零件，再把这段代码作为一个多行命令运行。

```python
import cad

a, b = cad.context.selection
print("两件零件有体积重叠" if a.interferes(b) else "没有重叠体积")
```

例如直径为 7.8 的圆柱穿过直径为 8 的同轴通孔时，两者的包围盒有重叠，实际材料之间还有间隙。此处使用实体内核的干涉判断。内核不支持时会返回错误。

### 四孔安装板

按 **Ctrl+Shift+R** 运行 [mounting_plate_3d.py](../python/examples/mounting_plate_3d.py)。示例创建并拉伸矩形，删除自己创建的构造线，再切四个通孔。修改文件末尾的 `mounting_plate()` 调用可以调整 `length`、`width`、`thickness`、`margin` 和 `radius`。

| 默认参数 | 应当得到的结果 |
| --- | --- |
| 120 × 80，厚 10 | 在空白图中留下一个实体，范围从 (0, 0, 0) 到 (120, 80, 10) |
| 半径 4，孔心距相邻两边各 12 | 孔心 X 取 12、108，Y 取 12、68，共四种组合 |
| 扣除四个圆柱 | 理论体积 96000 − 640π ≈ 93989.381。内核提供体积时脚本会校验 |
| 一次撤销 | 撤销整块板及本次创建的图层。脚本不会保存文件 |

## 5　录制与边界

**Ctrl+Shift+M** 打开[绘图录制器](06_绘图录制与Python模板.md)。开始录制后再创建主体和工具体。布尔回放只引用本次创建的对象，避免把旧图的句柄用于新图。模板仍只提取插入点 X、插入点 Y、长度 W、高度 H。W、H 调节平面布局，Z 高程、拉伸高度、半径按原值保留。跨图回放后需核对孔位及边距。视角导航不录入建模步骤。

当前范围为直接实体编辑，暂未实现特征历史树、三维草图约束、任意工作平面、装配约束或三维孔特征识别。已有 AI 孔位检查与孔表工具继续处理二维圆。

## 6　开发与验收

[构建完整宿主](../README.md#build)后，在仓库根目录用 PowerShell 分开运行两组测试。

```powershell
$out = 'build/x64-windows-md-zh/out/vs2022-x64-oda-release'
ctest --test-dir $out -C Release -R '^(Spatial[.]|Python[.]SpatialContract)' --output-on-failure
ctest --test-dir $out -C Release -R '^(OdaSdk[.]|Desktop[.])' --output-on-failure
```

第一组验证命令、进程协议、Qt 导航绘制及真实 CPython 绑定发出的编辑请求。第二组中 `OdaSdk.LinkAndLoad` 只检查数据库符号与 DLL 路径。`OdaSdk.Integration` 和 `Desktop.*` 需要有效的 ODA 运行授权，覆盖实体创建、运算、撤销、DWG 重开、视口与脚本回放。脚本集成测试还会重开安装板，在内存副本中放入五个圆柱。板中心的一根应有干涉，四个孔内的圆柱均应无干涉。测试不会把这些圆柱写回 DWG。

[zhpkg 登记](../package_tools/zhpkg/README.md)会核对已登记的三维模块。只有 Spatial 入口与依赖成对登记时才优先尝试加载，否则尝试 `ModelerGeometry`。变更 SDK 后重新登记并配置。若激活器显示有效但运行时报告 `RefreshToken ... 401 Unauthorized`，先用同一 SDK 的官方只读示例打开随包样图。若也复现，向 ODA 支持提供 SDK 版本、时间与错误码，不要发送令牌或授权文件。

| 实现位置 | 职责 |
| --- | --- |
| [核心几何](../coding/core/src/spatial.cpp) · [命令解析](../coding/commands/src/input.cpp) | 校验尺寸、旋转轴及视角，解析参数与十六进制句柄 |
| [实体适配](../coding/oda/src/solids.cpp) · [视口](../coding/oda/src/viewport.cpp) | 原生建模、实体快照、正交相机和屏幕锚点缩放 |
| [导航立方体](../coding/app/ui/view_cube.cpp) · [参数窗口](../coding/app/drawing/drafting_dialogs.cpp) | Qt 显示、命中检测和主体确认 |
| [Python SDK](../python/cad/__init__.py) · [录制生成器](../python/cad/_recording.py) | 公开接口和跨图纸回放 |
| [实体集成测试](../coding/oda/tests/drawing_test.cpp) · [脚本测试](../coding/app/tests/examples_test.cpp) | 实体范围、可用体积、事务回滚和保存重开 |
