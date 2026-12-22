# ![Agent-CAD · 可编程的二维制图与三维实体建模平台](docs/assets/readme/agent-cad.png)

<p align="center">
  <a href="#quickstart"><strong>快速上手</strong></a> ·
  <a href="#build"><strong>源码构建</strong></a> ·
  <a href="#modeling">三维建模</a> ·
  <a href="#python">Python 控制台</a> ·
  <a href="#recorder">绘图录制</a> ·
  <a href="#assistant">AI 助手</a> ·
  <a href="#architecture">架构</a> ·
  <a href="#guides">文档</a>
</p>

**Agent-CAD** 是一款可编程的 Windows 桌面 CAD。用 Qt 5 绘制二维轮廓，用 Open CASCADE 建立实体，再把重复操作录成 Python 脚本或插件命令。界面、脚本和 AI 助手共用同一套文档事务和撤销历史。

![四孔板的等轴测着色视图与模式切换栏](docs/assets/readme/occt-shaded.png)

> `main-occt` 为技术预览分支。`.agcad` 保存完整工程，`.step`、`.stp` 交换三维实体，暂不支持 DWG。建议用图纸副本评估。

<a name="quickstart"></a>

## 快速上手

首次使用请先[构建工程](#build)。之后双击 [start_cad.bat](build_tools/start_cad.bat) 启动，或将工程文件拖到该脚本上。

<a name="modeling"></a>

### 从二维轮廓到三维零件

1. 新建图纸，按 **Ctrl+9** 打开 CAD 命令栏。输入 `RECT 0,0 120,80`，按 **F3** 查看全图。
2. 点选矩形边线，输入 `EXTRUDE 10`。宿主保留二维轮廓，选中新实体并切到三维视图。
3. 在三维画布内**按住右键拖动**旋转视角。选中零件时绕选集中心旋转。拖动实体表面自由平移，拖动 X、Y、Z 箭头沿轴移动。按 **Esc** 可取消拖动。
4. **双击实体**修改中心和包围盒尺寸。按 **Ctrl+Z** 撤销整次修改。点画布左上角的 **二维绘图** 或 **三维建模** 返回各自取景。

想直接看成品，按 **Ctrl+Shift+R** 运行 [四孔安装板](python/examples/mounting_plate_3d.py)。[建模指南](docs/10_三维实体建模与Python接口.md)介绍切孔、布尔运算、精确移动和 STEP 导出。

| 场景 | 常用入口 |
| --- | --- |
| 二维制图 | 直线、圆弧、多段线、标注、文字与块。F7 栅格，F8 正交，F9 捕捉 |
| 三维建模 | 长方体、圆柱、球、拉伸、并交差、干涉检查、空间旋转与缩放、实体检查和最小间距测量 |
| 视图导航 | 右键拖动环绕，中键平移，滚轮缩放，F3 全图，Shift+F3 聚焦选集。左上角选择着色、线框或消隐 |
| 几何查询 | 在“三维 → 点选查询”中查看面面积、法向、边长、圆边半径和顶点坐标，可绕查询点旋转视角 |
| 局部查看 | 三维中从“视图”菜单隔离或临时隐藏选集，点左上角“恢复显示”返回全图 |
| 选择与编辑 | 从空白处向右框选完全包含的对象，向左也选相交对象。Shift 加选，Ctrl 移除 |
| 文件管理 | 多文档、保存副本、工作图备份、异常恢复。外部原件首次保存请另存到新路径 |

<a name="build"></a>
<a name="dependencies"></a>

## 从源码构建

准备 Windows x64、Visual Studio 2022 的 C++ 桌面开发组件（MSVC v143 和 Windows SDK）、Git、CMake 3.25+、PowerShell 7 和常规 x64 CPython 3.13（含头文件及导入库）。

在仓库根目录用 PowerShell 7 执行。两个 [Git 子模块](.gitmodules) 使用 SSH 地址，请先确认账号有读取权限。

```powershell
git submodule update --init --recursive
.\build_tools\cmake_configure.bat
.\build_tools\cmake_build.bat
.\build_tools\cmake_test.bat
.\build_tools\start_cad.bat
```

默认构建 Release。首次配置自动引导 vcpkg，按[清单](package_tools/vcpkg.json)安装依赖。**OCCT 由 vcpkg 内置的 `opencascade` 端口下载和编译**，无需另装 SDK。缓存未命中时首次编译耗时较长。

VS Code 打开仓库根目录，安装 Microsoft C/C++ 扩展，确保 `PATH` 包含 CPython 3.13 安装目录，按 **F5** 启动 Debug。更多操作见[构建、缓存与依赖升级](package_tools/README.md)。

<a name="python"></a>

## 在图纸里运行 Python

按 **Ctrl+Shift+P** 打开独立控制台。单行按 **Enter**，多行编辑区按 **Ctrl+Enter**。在新图中运行下面的代码，整次绘制可以一次撤销。

```python
import cad

doc = cad.context.active_document
with doc.transaction("四孔板"):
    cad.draw.rectangle((0, 0), (120, 70))
    for x in (15, 105):
        for y in (15, 55):
            cad.draw.circle((x, y), 6)

cad.ops.execute("ZOOM_EXTENTS")
```

![控制台中绘制四孔板并添加文字](docs/assets/readme/python-console.gif)

`cad` 依赖桌面宿主提供的原生模块。脚本以当前用户权限运行，图纸撤销不覆盖外部文件写入和网络请求。请只运行可信代码。参阅 [SDK](python/README.md) 和[类型声明](python/cad/__init__.pyi)。

### 把插件变成业务命令

在 **Python → 插件 → 加载清单** 加载[法兰](python/plugins/flange/plugin.json)和[孔工具](python/plugins/hole_tools/plugin.json)。运行 `FLANGE`，框选法兰后依次执行 `CENTERMARKS` 和 `HOLETABLE`。两次孔径均填 14，可得到八个孔的中心标记和孔位表。

![法兰、孔中心标记与孔位表](docs/assets/readme/flange-workflow.gif)

<a name="recorder"></a>

### 录制与回放

按 **Ctrl+Shift+M**，开始录制后手工绘图，停止时预览生成的 Python。可调整插入点 X、Y、长度 W、高度 H，在新图回放后导出脚本或发布为[插件命令](python/plugins/recording_PLATE4)。

![调整长度 W，在新图回放四孔板](docs/assets/readme/drawing-recorder.gif)

<a name="assistant"></a>

### AI 助手

按 **Ctrl+Shift+I**，在 **设置 → 模型连接** 填写网关和模型，勾选授权后依次点 **测试连接**、**测试工具调用**。助手把每条消息交给模型，模型按需查询图纸、测量选中实体或提出修改方案。你可以说「画一个圆，圆心 (50,30)，直径 30」，也可以说「创建一个球体，球心 50,30,20，半径 15」。

改图前会显示预览，只有点击 **确认执行** 才会写入。选中两个三维实体后，可以直接问「两者有干涉吗？最小间距是多少？」。详见[配置、数据范围与工具扩展](docs/09_CAD内置AI助手与知识库.md)。

![助手预览半径修改，确认后复核](docs/assets/readme/ai-assistant.gif)

孔位检查针对二维圆。运行 [检查样图](python/examples/assistant_holes.py)，在 **设置 → 知识库与规则** 选择 `EX-FLANGE-08`，再发送「修正孔位并制表」。企业使用前请替换[示例规则](knowledge/README.md)。

<a name="architecture"></a>

## 工程架构

每张图独立管理选择集、视角和编辑历史。脚本可读取事务中的新几何，视口只显示已提交的版本。

```mermaid
flowchart TD
    UI["Qt 工作区 · CAD 命令栏"] --> Session["Session · 选择集与命令"]
    Scripts["控制台 · 脚本 · 插件"] --> SDK["cad · CPython · pybind11"]
    Assistant["AI 助手 · 模型网关"] <--> Runtime["多轮工具调用"]
    Runtime <--> Tools["工具校验 · 预览与确认"]
    Tools --> SDK
    SDK --> Session
    Session --> Document["OCCT Document · 事务与撤销"]
    Document --> Model["Model · 二维几何 · TopoDS_Shape"]
    Document --> Scene["已提交的只读场景"]
    Scene --> View["Viewport · 投影 · 着色 · 拾取"]
    Document --> Project["工程 .agcad · STEP 交换"]
    Project --> Storage["文件保护 · 重开校验 · 备份"]
    Session --> Recorder["绘图录制器"]
    Recorder --> Export["Python 源码 · 插件清单"]
    SDK --> Registry["动态操作注册表\nSDK · 插件 · AI 共用"]
    Registry --> Tools
```

Python SDK、插件和 AI 助手共用 [动态操作注册表](python/cad/_operation_registry.py)。SDK 在导入时登记公开能力，插件在加载成功后发布命令或动态操作，助手只读取标记为可调用并带执行器的操作。模型生成参数后，宿主负责预览、确认、事务提交和结果复核。

<a name="guides"></a>

## 文档导航

| 主题 | 进一步阅读 |
| --- | --- |
| 工程总览 | [模块层次、动态操作注册表和代码调用树](docs/00_工程总览与代码调用树.md) |
| 工程导览 | [目录、模块和常用操作链路](docs/01_工程结构与OCCT开发指南.md) |
| 桌面使用 | [文件保存与恢复](docs/02_宿主操作与验证记录.md) · [工作区布局](docs/03_工程工作区操作与界面架构.md) |
| 三维建模 | [建模命令、视图与 Python 接口](docs/10_三维实体建模与Python接口.md) · [四孔安装板](python/examples/mounting_plate_3d.py) |
| 开发路线 | [当前能力、缺口与分阶段验收目标](docs/12_三维CAD功能缺口与建设路线.md) |
| 工程绘图 | [几何与编辑](docs/04_二维绘图编辑与Python接口.md) · [标注、块与阵列](docs/07_二维工程制图与Python接口.md) |
| Python 开发 | [交互控制台](docs/05_Python交互控制台.md) · [绘图录制与模板](docs/06_绘图录制与Python模板.md) · [插件与脚本案例](docs/08_Python插件与脚本案例.md) |
| 智能辅助 | [助手与网关](docs/09_CAD内置AI助手与知识库.md) · [工具注册与源码调用链](docs/14_AI助手工具注册与源码调用链.md) · [知识库维护](knowledge/README.md) |
| 运行时排查 | [线程模型与排查指南](docs/11_运行时线程模型与排查指南.md) |
| 构建依赖 | [端口、缓存与依赖维护](package_tools/README.md) · [vcpkg 清单](package_tools/vcpkg.json) |

## 许可与第三方组件

分发前请核对 Qt、Python、OCCT 等组件的许可。OCCT 的 LGPL 2.1 许可和例外条款随端口安装到 `share/opencascade/copyright`。本仓库暂未声明独立的开源许可证。
