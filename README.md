# ![Agent-ODA · 可编程的 DWG 二维制图与三维建模平台](docs/assets/readme/agent-oda.png)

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

**Agent-ODA** 是一款支持 Python 二次开发的 Windows 桌面 CAD。你可以在同一张 DWG 中手工绘图、运行脚本、检查孔位，还能把绘图过程录成 Python 模板，调好参数后发布为一条 CAD 命令。

下图用两个 Python 插件绘制八孔法兰、标记孔中心并生成孔位表。每个圆、每条中心线和表格文字都可继续编辑。

![在 Agent-ODA 中输入 FLANGE 绘制法兰，框选后用 CENTERMARKS 标记八个孔，再运行 HOLETABLE 生成孔位表](docs/assets/readme/flange-workflow.gif)

> [!IMPORTANT]
> **仓库不含 ODA Drawings C++ SDK。** 构建完整 CAD 需要自行从 [ODA 官方网站](https://www.opendesign.com/products/drawings) 获取开发包并完成授权，也可[申请官方试用](https://www.opendesign.com/free-trial)。构建还依赖两个 Git 子模块，请先核对[访问条件](#dependencies)。
>
> 当前版本面向技术评估，包含二维制图与三维实体建模技术预览，暂未提供生产安装包。三维运算取决于本机 ODA 建模模块及许可。建议先用仓库样例或图纸副本验证自己的工作流程。

## 功能概览

| 工作场景 | 可用功能 |
| --- | --- |
| 二维绘图 | 直线、多段线、矩形、圆、三点圆弧，支持精确坐标、正交约束和对象捕捉 |
| 三维建模 | 长方体、圆柱、球体、轮廓拉伸，并集、差集与交集，实体干涉检查，空间移动、复制和绕任意轴旋转 |
| 空间浏览 | 方向立方体、七种标准视图、鼠标环绕、线框与消隐，查看包围盒和可用的体积数据 |
| 图形编辑 | 移动、复制、旋转、镜像、偏移、修剪、延伸、圆角、矩形阵列与环形阵列 |
| 工程表达 | 单行文字，水平、垂直、对齐、半径和直径标注，块定义、插入与参照管理 |
| 图纸管理 | 多文档标签、独立选集和撤销历史，可停靠的图层、属性与命令面板，DWG 另存、备份与恢复 |
| Python 扩展 | 独立控制台、脚本文件、带参数的插件命令，读取当前文档、图层、模型空间与选集 |
| 录制与复用 | 将已提交的绘图操作转成可读的 Python，调整模板参数，跨图回放并发布命令 |
| 智能辅助 | 查询几何、预览修改、确认执行，按本地知识库检查孔径与孔位，复核并更新孔位表 |

<a name="quickstart"></a>

## 快速上手

首次使用请先完成[源码构建](#build)。已配置的开发机可双击 [start_cad.bat](build_tools/start_cad.bat) 启动，也可以将 DWG 拖到这个文件上。

### 用三条命令绘制八孔法兰

1. 新建空白图，打开 **Python → 插件 → 加载清单**，依次加载 [法兰插件](python/plugins/flange/plugin.json) 和 [孔工具插件](python/plugins/hole_tools/plugin.json)。关闭插件管理器。
2. 按 **Ctrl+9** 打开 CAD 命令栏，输入 `FLANGE` 并回车。保留默认值，点击 **执行命令**。外径为 160，内径为 64，8 个 Ø14 孔均布在直径为 120 的分度圆上。
3. 从左向右框住整个法兰。输入 `CENTERMARKS`，将**筛选孔径设为 14**，得到 8 组十字中心线。
4. 保持选集，输入 `HOLETABLE`，**再次填写 14**。按 **F3** 查看全图，右侧应有 8 行孔位数据。筛选值为 0 时，内孔和外轮廓也会计入。
5. 按一次 **Ctrl+Z** 撤销孔位表，按 **Ctrl+Y** 恢复。使用 **保存副本** 输出新 DWG，重新打开即可检查各个图元。

插件只在本次进程中启用。管理器支持查看名称、版本、路径和状态，也可以停用或重新启用插件。

<a name="modeling"></a>

### 从一块板到四个通孔

新建空白图，按 **Ctrl+Shift+R** 运行 [mounting_plate_3d.py](python/examples/mounting_plate_3d.py)。脚本把矩形拉伸为 120 × 80 × 10 的板，用四根圆柱做差集，留下一个带四个 Ø8 通孔的 `3DSOLID`。按 **Ctrl+Z** 可撤销整次建模。

也可以在 **三维** 菜单打开参数窗口，或在 CAD 命令栏逐行输入下面的命令。在这个例子里，板绕 X 轴立起，最后一条命令将视角切到等轴测。

```text
BOX 0,0,0 120 80 10
ROTATE3D 0,0,0 1,0,0 90
VISO
```

按住 **Shift + 中键** 拖动环绕观察，点击右上角方向立方体切换视角。输入 `HIDE` 消隐，`WIREFRAME` 恢复线框，`VTOP` 回到俯视。[查看三维建模、Python 接口与验收方法](docs/10_三维实体建模与Python接口.md)

### 换一张图试试

| 机械制图 | 建筑与室内 |
| :---: | :---: |
| ![五段阶梯轴的主视图、端视图与 A3 横向图框](docs/assets/example-shaft.png) | ![办公平面中的工位、会议桌椅与家具编号](docs/assets/example-tagged.png) |
| 先运行 [阶梯轴](python/examples/stepped_shaft.py)，再叠加 [A3 图框与标题栏](python/examples/sheet_frame.py) | 运行 [办公平面](python/examples/office_plan.py)，加载 [块工具](python/plugins/block_tools/plugin.json) 后框选家具，用 `BLOCKTAG` 编号 |

仓库提供 [12 个脚本](python/examples) 和 [7 个插件](python/plugins)，插件共包含 9 条示例命令。按 **Ctrl+Shift+R** 运行脚本文件，插件则通过清单加载。更多案例包括[带标注的安装板](python/examples/dimensioned_plate.py)、[柱网](python/plugins/column_grid/plugin.json)与[重复图元检查](python/examples/check_geometry.py)。

<details>
<summary><strong>工作区快捷键与选择方式</strong></summary>

| 操作 | 入口 |
| --- | --- |
| 平移、缩放、显示全图 | 中键拖动、滚轮缩放、F3 |
| 栅格、正交、对象捕捉 | F7、F8、F9 |
| 框选与调整选集 | 向右拖框选完全包含的对象，向左拖框也选相交对象。Shift 加选，Ctrl 移除 |
| CAD 命令栏 | Ctrl+9。可输入 `LINE 0,0 120,0` 或 `CIRCLE 60,30 12`，↑ / ↓ 翻阅历史 |
| 取消交互 | Esc 或右键取消尚未提交的预览 |
| 图层和属性 | 右侧指定绘制目标层。双击绿色属性值可在命令栏编辑。多选圆后用 `RADIUS 6` 批量修改 |
| 保存与另存为 | Ctrl+S、Ctrl+Shift+S |
| 找回窗口 | 在 **视图** 菜单重新打开面板或重置工作区布局 |

</details>

<a name="python"></a>

## 在图纸里运行 Python

按 **Ctrl+Shift+P** 打开独立的 Python 控制台。单行输入按 **Enter** 执行，多行编辑器按 **Ctrl+Enter** 运行选区或整段。每张图纸都有自己的输入和变量，Python 输出与 CAD 命令历史分开显示。

在一张新图中粘贴下面的代码。矩形和四个孔在一个事务中创建，运行后控制台应输出 `对象数量 5`。

```python
import cad

doc = cad.context.active_document
with doc.transaction("四孔板"):
    cad.draw.rectangle((0, 0), (120, 70))
    for x in (15, 105):
        for y in (15, 55):
            cad.draw.circle((x, y), 6)

cad.ops.execute("ZOOM_EXTENTS")
print("对象数量", len(doc.model_space))
```

![多行编辑器绘制四孔板，单行输入添加文字，分两次撤销文字和整块板](docs/assets/readme/python-console.gif)

再在单行框输入 `cad.draw.text((38, 33), 'PLATE  120 x 70', height=4)`。回到画布按两次 **Ctrl+Z**，第一次移除文字，第二次撤销整块板。

`cad` 由桌面宿主提供，依赖内置模块 `_cad_native`。在普通 Python 终端中运行这些脚本无法访问图纸。开发时可以查阅 [Python SDK 使用说明](python/README.md)、[类型声明](python/cad/__init__.pyi) 和[插件命令源码](python/plugins/flange/main.py)。

<a name="recorder"></a>

## 把手工绘图变成可复用命令

按 **Ctrl+Shift+M** 打开绘图录制器，点击 **开始录制**。在图中建层、画外框和安装孔，再从状态栏停止录制。录制器会根据成功提交的编辑生成 Python 源码，可直接预览或导出 `.py`。

![录制一个 120 × 80 的四孔板，查看生成的 Python，将长度 W 改为 180 后在新图回放](docs/assets/readme/drawing-recorder.gif)

模板最多提取四个参数，分别是**插入点 X、插入点 Y、长度 W、高度 H**。示例把 W 从 120 改成 180，孔心的横向位置按比例变化，半径仍为 5。若设计要求孔到边缘的距离固定，可在导出的脚本中改写孔心计算。

选择 **新图回放** 核对结果。回放中途失败时，本次图形变更会整批回滚。回放成功后输入命令名，点击 **发布插件**，再加载生成的 `plugin.json`。下次在 CAD 命令栏输入该命令，就能填写尺寸重新绘制。可直接查看[生成的脚本](python/examples/recorded_plate.py)和 [PLATE4 插件样例](python/plugins/recording_PLATE4)。

录制从点击开始时生效，已有 DWG 无法还原此前的绘图顺序。偏移、修剪等操作暂不支持生成脚本，详见[录制范围与跨图对象匹配](docs/06_绘图录制与Python模板.md)。

<a name="assistant"></a>

## 通过对话读图与改图

按 **Ctrl+Shift+I** 打开 AI 助手。新图中先用 CAD 命令 `CIRCLE 50,30 15` 画一个圆，按 **F3** 显示全图。接下来这段对话可完全在本机运行。

| 发送给助手 | 在图中核对 |
| --- | --- |
| 这个圆的半径是多少？ | 读取图元，返回 15 |
| 把这个圆的半径减半 | 点 **定位预览** 对比原圆和绿色虚线。核对圆心后点 **确认执行** |
| 它的面积是多少？ | 重新读取修改后的圆，得到约 176.71 平方图形单位 |

![左侧画布预览圆的半径从 15 变为 7.5，右侧对话确认修改并复核面积](docs/assets/readme/ai-assistant.gif)

**按规范复核孔位**也可以在本机完成。另开一张空白图，运行 [assistant_holes.py](python/examples/assistant_holes.py)，在 **设置 → 知识库与规则** 选择 `EX-FLANGE-08`，发送「修正孔位并制表」。样图中有一个孔径偏小、一个孔心偏移。确认后会修正两个孔并更新原表的三个单元格，整次改动可一步撤销。[示例规则](knowledge/hole_rules.json) 用于演示，企业规范可按[知识库维护说明](knowledge/README.md)另行配置。

**连接自建网关**时，在 **设置 → 模型连接** 填写地址、模型名与 API 密钥。支持 Chat Completions 和 Responses。点击 **保存配置和密钥** 后，密钥由当前用户的 Windows 凭据管理器保存，联网发送需在每次启动后重新授权。模型只能提出受支持的操作，宿主核对目标并等待用户确认后才写图。[查看连接配置与数据发送范围](docs/09_CAD内置AI助手与知识库.md)

<a name="build"></a>

## 从源码构建

以下命令在仓库根目录的 **PowerShell 7** 中运行。完整桌面版始终包含 Python，基础库可独立构建。

### 1. 准备开发环境

| 依赖 | 要求 |
| --- | --- |
| 系统与工具链 | Windows x64，Visual Studio 2022，安装“使用 C++ 的桌面开发”、MSVC v143 与 Windows SDK |
| 构建工具 | Git、CMake 3.25 或更高版本、PowerShell 7，确保 `git`、`cmake`、`ctest`、`pwsh` 可从终端运行 |
| Python | 常规 x64 CPython 3.13 安装，包含标准库、`python313.dll`、`Python.h` 和 `python313.lib` |
| vcpkg | 由[项目清单](package_tools/vcpkg.json)管理 Qt 5、Qt Advanced Docking System、Abseil、pybind11 头文件与 GoogleTest |
| DWG 引擎 | 自行取得 ODA Drawings C++ SDK。当前验证环境为 27.10 试用版，使用 `vc16_amd64dll` 目录结构 |

<a name="dependencies"></a>

### 2. 初始化依赖

通过 Git 检出源码后执行以下命令。第一次配置时 CMake 会自动引导 vcpkg 并安装清单依赖，需要网络访问和足够的构建空间。

```powershell
git submodule update --init --recursive
git submodule status
```

[.gitmodules](.gitmodules) 使用 SSH 地址。请确认本机 Git 已配置 SSH，且账号能访问 `package_tools/vcpkg` 和 `package_tools/vcpkg-overlay` 对应的仓库。**后者可能需要额外的读取权限**，其中包含 `x64-windows-md-zh` 和 Qt 5 版停靠库的自定义端口。若提示 `Repository not found`，请先向维护者确认访问权限或获取匹配的授权镜像。仅下载主仓库 ZIP 会缺少这些内容。

### 3. 获取并登记 ODA

从 [ODA Drawings](https://www.opendesign.com/products/drawings) 获取有权使用的 **C++ 开发包**。使用[试用版](https://www.opendesign.com/free-trial)时，按官方流程完成申请、下载和激活，再把下方路径换成实际安装目录。该目录下应直接包含 `Kernel`、`Drawing`、`lib` 和 `exe`。

```powershell
$sdk = 'C:\SDK\ODA\ODAToolkit'
.\package_tools\zhpkg\Register-OdaTrial.ps1 -SdkRoot $sdk
```

[登记工具](package_tools/zhpkg/README.md) 在 `3rd/zhpkg` 生成本机配置，记录头文件、链接库和运行模块的位置及校验信息。SDK 保留在原安装目录。更换安装包时先核对来源和版本，再用 `-Replace` 更新登记。其他获授权的动态开发包请按[通用登记脚本](package_tools/zhpkg/Register-OdaDrawings.ps1)配置。

### 4. 编译、测试并启动

依次运行，前一步成功后再继续。完整桌面版使用 `vs2022-x64-oda-release` 预设。

```powershell
.\build_tools\cmake_configure.bat vs2022-x64-oda-release
.\build_tools\cmake_build.bat vs2022-x64-oda-release
.\build_tools\cmake_test.bat vs2022-x64-oda-release
.\build_tools\Start-Oda.ps1
```

生成目录为 `build/x64-windows-md-zh/out/vs2022-x64-oda-release/`，其中包括 `Agent-ODA.sln` 和 `bin/Release/Agent-ODA.exe`。推荐使用[启动脚本](build_tools/Start-Oda.ps1)，它会校验登记的运行库并为当前进程准备 ODA、Qt 和 Python 搜索路径。

<details>
<summary><strong>没有 ODA 时可构建哪些目标？</strong></summary>

初始化两个子模块后，可先构建几何、文件保护、字节审计工具及对应测试。此路径不生成 CAD 窗口，也无法在宿主中运行脚本。

```powershell
.\build_tools\cmake_configure.bat vs2022-x64-release
.\build_tools\cmake_build.bat vs2022-x64-release
.\build_tools\cmake_test.bat vs2022-x64-release
```

基础库还提供 `vs2022-x64-debug` 和 `vs2022-x64-relwithdebinfo`。全部预设见 [CMakePresets.json](coding/CMakePresets.json)。

</details>

<details>
<summary><strong>如何用 VS Code 调试？</strong></summary>

完成 SDK 登记，使用 VS Code 打开仓库根目录并安装 Microsoft C/C++ 扩展。按 **F5** 选择 **Agent-ODA · 调试 CAD**。在 [ScriptController::execute](coding/app/scripting/script_controller.cpp) 设置断点，再按 **Ctrl+Shift+R** 运行 [inspect_current.py](python/examples/inspect_current.py)。

Debug 宿主与 `cad_python.dll` 在调试器中运行，通过本机匿名管道访问独立的 Release 进程 `oda_worker.exe`。SDK 适配层的断点不会在桌面进程中命中。使用试用包时请勿将调试器附加至加载 SDK 的进程。

```powershell
.\build_tools\Build-CadDebug.ps1 -Configure
Push-Location coding
try {
    cmake --build --preset vs2022-x64-cad-debug --target oda_integration_tests workspace_tests
    ctest --preset vs2022-x64-cad-debug
} finally {
    Pop-Location
}
```

</details>

<details>
<summary><strong>找不到 DLL、无法启动或测试失败时如何定位？</strong></summary>

```powershell
.\build_tools\Start-Oda.ps1 -Target oda_sdk_probe
.\build_tools\Start-Oda.ps1 -Arguments @('--check-startup')
$LASTEXITCODE
```

- **SDK 探针**用于检查实际加载的数据库 DLL 是否与登记一致。运行模块缺失或摘要变化时，先检查安装目录和登记信息。
- **试用授权**出现 `Trial error` 或 `401 Unauthorized` 时，请在 ODA 官方激活器中重新登录并核对试用状态。登记成功只代表本机能找到开发包。
- **启动自检**成功返回 0。返回 1 表示初始化失败，2 表示指定图纸未能打开，3 表示视口未就绪。Python 导入失败时请检查输出目录的 `python-home.txt`、`cad_python.dll` 和 `python/cad`。
- **测试日志**位于对应预设目录的 `Testing/Temporary/LastTest.log`。真实 DWG 测试需要可正常初始化的 SDK 环境。

</details>

<a name="architecture"></a>

## 工程架构

Release 桌面版在一个进程内运行。Qt 负责交互，CPython 通过 pybind11 访问宿主提供的文档与命令服务。脚本、插件和助手复用同一套图纸操作，ODA 适配层负责数据库和视口。

```mermaid
flowchart TD
    UI["Qt 工作区 · CAD 命令栏"] --> Session["文档会话 · 选择集 · 事务与撤销"]
    Scripts["Python 控制台 · 脚本 · 插件"] --> SDK["cad Python SDK · pybind11"]
    Assistant["AI 助手 · 本地规则 · 可选模型网关"] --> Tools["工具校验 · 预览与确认"]
    Tools --> SDK
    SDK --> Session
    Session --> ODA["ODA Drawings 适配层"]
    ODA --> View["DWG 数据库 · 视口"]
    ODA --> Storage["文件保护 · 保存校验 · 备份"]
    Session --> Recorder["绘图录制器"]
    Recorder --> Export["Python 源码 · 插件清单"]
```

| 模块 | 从这里读起 |
| --- | --- |
| [桌面工作区](coding/app/workspace) · [绘制交互](coding/app/drawing) | 停靠面板、命令输入、拾取、捕捉、绘制预览与异常恢复 |
| [核心](coding/core) · [命令](coding/commands) | 几何、模型快照、文档级选择、编辑历史和同步命令 |
| [ODA 适配](coding/oda) · [文件保护](coding/storage) | 运行时、数据库所有权、视口、原件身份检查与安全写盘 |
| [Python 绑定](coding/python) · [公开接口](python/cad) | 解释器、对象代理、命令注册和脚本执行 |
| [录制器](coding/app/recording) · [源码生成](python/cad/_recording.py) | 提交记录、参数提取、回放验证与插件发布 |
| [助手界面](coding/app/assistant) · [网关与规则](coding/assistant) · [本地工具](python/cad/_assistant.py) | 多轮对话、结构化动作、知识检索与事务复核 |
| [桌面集成测试](coding/app/tests) · [数据库测试](coding/oda/tests) | 真实图纸读写、交互、插件、回放、模型协议与高 DPI 验证 |

## 图纸与脚本安全

- **外部 DWG 受原件保护。** 首次保存请用 **另存为** 指定新文件名。当前会话中另存到本机固定 NTFS 磁盘的工作图可以连续保存，并保留前一版备份。关闭后重新打开仍按外部原件处理。
- **保存副本**会生成独立 DWG，保留当前路径和修改标记。默认每 5 分钟检查未保存的变更，每张图保留两版恢复副本。恢复后请核对内容并另存。
- **脚本和插件使用当前用户权限。** 只运行可信代码。图形事务可撤销图纸编辑，外部文件写入和网络请求不在撤销范围内。

<details>
<summary><strong>如何检查原图文件是否发生变化？</strong></summary>

`dwg_audit` 读取文件头并计算 SHA-256。将示例路径替换为自己的样图，先记录指纹，完成操作后再执行最后一条命令。

```powershell
$tool = '.\build\x64-windows-md-zh\out\vs2022-x64-oda-release\bin\Release\dwg_audit.exe'
$source = 'C:\Drawings\sample.dwg'
$record = & $tool $source | ConvertFrom-Json
if ($LASTEXITCODE -ne 0) { throw $record.error }

# 在 CAD 中完成操作后，对原文件重新检查
& $tool --expect $record.sha256 $source
```

退出码 0 表示读取成功或摘要匹配，2 表示参数错误，3 表示源文件错误，4 表示摘要不同，5 表示输出失败。图形语义需另行打开 DWG 核对。

</details>

<a name="guides"></a>

## 文档导航

| 主题 | 进一步阅读 |
| --- | --- |
| 桌面使用 | [文件保存与恢复](docs/02_宿主操作与验证记录.md) · [工作区布局](docs/03_工程工作区操作与界面架构.md) |
| 三维建模 | [建模命令、视图与 Python 接口](docs/10_三维实体建模与Python接口.md) · [四孔安装板](python/examples/mounting_plate_3d.py) |
| 工程绘图 | [几何与编辑](docs/04_二维绘图编辑与Python接口.md) · [标注、块与阵列](docs/07_二维工程制图与Python接口.md) |
| Python 开发 | [交互控制台](docs/05_Python交互控制台.md) · [绘图录制与模板](docs/06_绘图录制与Python模板.md) · [插件与脚本案例](docs/08_Python插件与脚本案例.md) |
| 智能辅助 | [助手与网关](docs/09_CAD内置AI助手与知识库.md) · [知识库维护](knowledge/README.md) |
| 构建依赖 | [ODA 开发包登记与校验](package_tools/zhpkg/README.md) · [vcpkg 清单](package_tools/vcpkg.json) |

## 许可与第三方组件

本仓库未附带 ODA SDK、激活器、许可文件或运行库。使用、部署和分发 ODA 及其他第三方组件前，请核对相应授权范围。仓库当前未声明独立的开源许可证。

This application incorporates Open Design Alliance software pursuant to a license agreement with Open Design Alliance.

Open Design Alliance Copyright (C) 2002-2026 by Open Design Alliance. All rights reserved.
