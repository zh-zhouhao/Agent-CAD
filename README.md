# PythonOda

基于 ODA Drawings 的 Windows 桌面 CAD，使用 Qt 5 Widgets 和 Qt Advanced Docking System 构建可停靠工作区。核心与桌面层采用 Abseil。所有 CAD 宿主均嵌入 CPython，通过 pybind11 调用同一套文档和命令服务。当前是本机技术评估版本。外部打开的 DWG 受原件保护。先另存为新工作图，本次会话即可连续保存并保留上一版备份。请在自有样图上评估，不要分发试用组件。操作流程、恢复办法和实测边界见 [宿主操作与验证记录](docs/02_宿主操作与验证记录.md)。

**CAD 内置 AI 助手**　按 **Ctrl+Shift+I** 打开。在同一对话中发送“画圆，圆心 (50, 30)，半径 15”，确认后说“把这个圆的半径减半”。点 **定位预览** 核对两个圆，再点 **确认执行**。接着问“它的面积是多少？”。这些短句可直接在本机执行。其他自然语言问答在 **设置 → 模型连接** 配置自建网关。点 **保存配置和密钥** 后，下次启动可自动沿用本机 Windows 凭据管理器中的密钥，联网授权仍需重新勾选。

**孔位复核**　新图按 **Ctrl+Shift+R** 运行 [孔位样图](python/examples/assistant_holes.py)，在助手的 **设置 → 知识库与规则** 选择 `EX-FLANGE-08`，返回对话发送“修正孔位并制表”，核对两处偏差再确认。本地检查无需配置模型。见 [助手操作与开发说明](docs/09_CAD内置AI助手与知识库.md) 和 [知识库维护说明](knowledge/README.md)。

**Python 案例库**　从 [插件与脚本案例手册](docs/08_Python插件与脚本案例.md) 选一条工作流程。新建图后可直接运行 [阶梯轴脚本](python/examples/stepped_shaft.py)，也可以加载 [法兰](python/plugins/flange/plugin.json) 和 [孔工具](python/plugins/hole_tools/plugin.json)，依次执行 `FLANGE`、`CENTERMARKS`、`HOLETABLE`。框选默认法兰后，后两条命令的筛选孔径都填 14。

**二维工程制图**　从“标注”“块”和“编辑”菜单使用文字、尺寸标注、块管理、镜像、矩形和环形阵列、延伸及圆角。新建图后按 Ctrl+Shift+R 运行 [带标注的四孔板](python/examples/dimensioned_plate.py)，详见 [二维工程制图与 Python 接口](docs/07_二维工程制图与Python接口.md)。

**工作区操作**　拖动图层、属性或命令行的标题可改变停靠位置。关闭后可在“视图”菜单找回，Ctrl+9 直接唤起命令行。F7 控制栅格和 XY 方向，F9 单独控制对象捕捉。详见 [工程工作区操作与界面架构](docs/03_工程工作区操作与界面架构.md)。

**Python 控制台**　按 **Ctrl+Shift+P** 打开独立窗口。单行输入 `len(cad.context.active_document.model_space)` 后按 Enter。多行代码可以直接粘贴，按 Ctrl+Enter 运行全部或选区。详见 [Python 交互控制台](docs/05_Python交互控制台.md)。

**绘图录制器**　按 **Ctrl+Shift+M** 打开录制器，点“开始录制”，绘制完成后点状态栏的“停止录制”。预览 Python、调整参数并在新图回放。要反复使用，成功回放后发布插件，每次执行 CAD 命令时填写尺寸。见 [绘图录制与 Python 模板](docs/06_绘图录制与Python模板.md)。

## 在已配置的开发机上运行

1. 双击 [start_cad.bat](build_tools/start_cad.bat)，也可以把 DWG 拖到这个入口。启动脚本检查登记的运行库并为当前进程准备依赖路径。直接从资源管理器双击构建目录里的 exe 可能找不到 DLL。
2. 在工具栏点“插件”，再点“加载清单”，选择 [四孔板清单](python/plugins/plate/plugin.json)，关闭插件管理器。
3. 在底部命令栏输入 `PLATE` 并回车。预期为 160 × 90 的轮廓、4 个半径为 5 的孔，以及每个孔的十字中心线。点选圆周查看圆心、半径、法向与图层。
4. 点“保存副本”，指定新的 DWG 文件。再点“打开”检查副本。保存副本保持当前工作路径和修改标记。切回原标签，输入 `UNDO` 一次撤销整板，`REDO` 恢复。
5. 点“运行脚本”选择 [inspect_current.py](python/examples/inspect_current.py)，在 Python 控制台查看模型空间统计。更多示例见 [Python 开发说明](python/README.md)。

脚本在当前用户权限下同步执行。只运行已审查的可信脚本和插件。激活器、开发包、本机配置、生成的图纸都不进入 Git。

## 原生操作

| 入口 | 行为 |
| --- | --- |
| 新建、打开、标签页 | 每份图纸分别持有数据库、选择、绘制目标层和撤销历史。打开失败保留原标签 |
| 鼠标操作 | 中键拖动平移，滚轮以光标为锚点缩放，F3 全图。左至右框选包含对象，右至左框选相交对象，Shift 加选，Ctrl 移除 |
| 直线、圆 | 依次选取两点，Esc 或右键取消。命令栏可精确输入 `LINE 0,0 120,0`、`CIRCLE 60,30 12` |
| 图层和属性 | `LAYER 轮廓` 新建绘制目标层，`CHPROP 轮廓` 批量改层。右侧列表指定后续绘制目标，不改变图纸中已有的 CLAYER |
| 编辑 | `MOVE 10,-5` 和 `ERASE` 对选择集执行一次批量操作。`UNDO`、`REDO` 管理编辑历史。`ZOOM_EXTENTS` 显示全图 |
| 保存与另存 | Ctrl+S 保存，Ctrl+Shift+S 另存为，保存副本保持工作路径与修改状态。工作图限本会话另存产生的本地固定 NTFS 文件，关闭再打开后按外部原件保护 |
| 恢复 | 每 5 分钟为发生变化的未保存图纸建立恢复副本，每张保留两版。文件菜单支持手动创建和检查恢复图 |
| 精确绘制 | F9 开关端点与圆心捕捉。输入 `LINE` 或 `CIRCLE`，可混合点击、输入坐标和输入半径。命令栏 ↑ ↓ 翻阅历史 |
| 图层与属性 | 图层列表支持查找、锁定、解锁、隐藏和显示。选中单个对象后双击绿色属性值，在命令栏编辑并回车。选中多个圆可输入 `RADIUS 6` |
| 工作区 | 最多记录 10 个最近打开的 DWG，同一路径切回已有标签。退出时记住布局、栅格和捕捉开关。视图菜单可重置布局 |

## 从源码构建

在仓库根目录使用 PowerShell 7、VS2022 的 C++ 桌面工作负载、Windows SDK、CMake 3.25 及以上版本和 Git。构建宿主还需要 x64 CPython 3.13 的解释器、标准库、开发头文件与导入库。pybind11 头文件由 vcpkg 自定义端口统一提供。使用试用包请按本机评估条件运行 Release，避免附加调试器。

```powershell
git submodule update --init --recursive
# 本机开发包已经登记。新设备应先按 package_tools/zhpkg/README.md 在许可范围内登记。
.\build_tools\cmake_configure.bat
.\build_tools\cmake_build.bat
.\build_tools\cmake_test.bat
.\build_tools\Start-Oda.ps1
```

| 预设 | 用途 |
| --- | --- |
| `vs2022-x64-debug`、`vs2022-x64-release`、`vs2022-x64-relwithdebinfo` | 仅构建基础库、测试和工具，不生成 CAD 宿主 |
| `vs2022-x64-cad-debug` | 调试完整的 `PythonOda.exe` 和 `cad_python.dll`，真实图纸和视口由 Release 版 `oda_worker.exe` 提供 |
| `vs2022-x64-oda-release` | 三个批处理的默认预设。构建 Qt/ODA 宿主、`cad_python.dll` 和 `python/cad`，运行桌面、脚本、插件与真实 DWG 集成测试 |

从旧工程切换时，重新执行上面三条构建和测试命令，并在 VS 中打开 `vs2022-x64-oda-release` 下的解决方案。启动器从 `python-home.txt` 读取配置时选定的 CPython 目录。宿主在打开图纸前初始化解释器并导入 `cad._host`。组件缺失、版本不匹配或导入失败时停止启动并报告原因。第三方脚本和插件仍需用户明确选择。

要在隐藏窗口检查启动，可执行 `.\build_tools\Start-Oda.ps1 -Arguments @('--check-startup')`。自检返回 0 表示工作区就绪，1 表示初始化失败，2 表示指定图纸打开失败，3 表示视口未就绪。

生成的解决方案位于 `build/x64-windows-md-zh/out/<预设>/PythonOda.sln`。同一目录下的 `Testing/Temporary/LastTest.log` 包含内部 GoogleTest 用例。`app/` 保存界面截图和本次测试生成的独立 DWG。`build/acceptance/2026-12-20-ui/` 是本机留存的工作区截图、样图与测试记录，清理构建目录前可自行保留生成物。

## 用 VS Code 调试桌面程序

1. 在 VS Code 打开仓库根目录，确保已安装 Microsoft C/C++ 扩展。按 **F5** 启动 **PythonOda · 调试 CAD**。首次会构建两个目标，后续按源文件变动增量构建。
2. 例如在 [ScriptController::execute](coding/app/scripting/script_controller.cpp#L84) 的 `auto &session = canvas.session;` 设置断点。进入 CAD 后按 **Ctrl+Shift+R**，选择 [inspect_current.py](python/examples/inspect_current.py)。这个断点在选择脚本后触发，程序启动时不会自动执行脚本。
3. 按 **F10** 执行当前行后查看 `session`，按 **F5** 继续。也可以在界面、命令、几何和 Python 绑定的 C++ 源文件中设置断点。

调试器只附加到 Debug 版桌面进程。它通过本机匿名管道调用独立的 Release 进程，后者使用原有 ODA 适配层和真实数据库。请勿将调试器附加到试用版 SDK 进程。位于 `coding/oda/src` 的 SDK 适配代码及在该进程内执行的文件存储代码不会命中桌面进程的断点。正常 Release 构建和 `Start-Oda.ps1` 仍使用单进程。

可在根目录用 `./build_tools/Build-CadDebug.ps1 -Configure` 重新配置并构建。要验证两个进程之间的调用，构建后执行以下命令。

```powershell
Set-Location coding
cmake --build --preset vs2022-x64-cad-debug --target oda_integration_tests workspace_tests
ctest --preset vs2022-x64-cad-debug
```

## 源码阅读顺序

| 文件或目录 | 重点 |
| --- | --- |
| [构建入口](coding/CMakeLists.txt) 和 [包工具](package_tools) | 沿用 ZhFramework 的 vcpkg 子模块、清单基线和 `x64-windows-md-zh`。原工程业务代码未移入 |
| [ODA 登记](package_tools/zhpkg/README.md) | 原地登记、运行库校验、配置隔离 |
| [运行时](coding/oda/src/runtime.cpp)、[文档](coding/oda/src/drawing.cpp)、[编辑](coding/oda/src/editing.cpp) | 初始化、数据库所有权、读写与事务撤销 |
| [核心](coding/core) 和 [文件保护](coding/storage) | 空间几何、快照差异、原件保护、基线与备份 |
| [停靠布局](coding/app/workspace/workspace_docks.cpp)、[面板](coding/app/workspace/workspace_panels.cpp)、[动作](coding/app/workspace/workspace_actions.cpp) | ADS 持久化、面板交互、Abseil 动作注册与状态联动 |
| [界面绘制](coding/app/ui) | 深色主题、高 DPI 矢量图标、模型栅格与方向标记 |
| [工作图和设置](coding/app/workspace/workspace_files.cpp)、[恢复目录](coding/app/workspace/recovery.cpp) | 工作路径、保存点、正常关闭和异常退出 |
| [捕捉](coding/app/drawing/snap_index.cpp) | 逻辑像素索引、端点和圆心 |
| [视口](coding/oda/src/viewport.cpp) 和 [画布](coding/app/drawing/canvas.cpp) | ODA WinBitmap、投影、平移缩放、拾取与预览 |
| [会话](coding/commands/src/session.cpp) 和 [主窗口](coding/app/workspace/workspace.cpp) | 文档级选择、精确输入、命令、交互、关闭确认 |
| [Python 控制台](coding/app/scripting/python_console.cpp)、[代码编辑](coding/app/ui/python_editor.cpp)、[交互解释](python/cad/_console.py) | 每图一份输入和变量，运行整段或选区，输出与 CAD 命令历史分开 |
| [录制器](coding/app/recording/recording_window.cpp)、[脚本模板](coding/app/recording/drawing_template.cpp)、[生成器](python/cad/_recording.py)、[命令参数](coding/app/scripting/plugin_command.cpp) | 从编辑记录生成脚本、绑定当前选集、验证回放并发布命令 |
| [脚本调度](coding/app/scripting/script_controller.cpp)、[绑定](coding/python/engine.cpp)、[Python 包](python/cad) | 解释器、GIL、短期对象代理、注册和失败处理 |
| [AI 助手](coding/app/assistant)、[模型协议及规则检索](coding/assistant)、[本地工具](python/cad/_assistant.py)、[共享孔位表](python/cad/hole_table.py) | [本机短句与追问](python/cad/_assistant_intents.py) 和模型共用 [几何工具](python/cad/_assistant_geometry.py)。宿主核对目标，用户确认后在事务内执行与复核 |
| [桌面集成测试](coding/app/tests)、[数据库测试](coding/oda/tests) | 可运行的验收场景与边界情况 |

## 原图字节审计

```powershell
$tool = '.\build\x64-windows-md-zh\out\vs2022-x64-oda-release\bin\Release\dwg_audit.exe'
$source = '.\build\acceptance\2026-12-20\Python四孔板.dwg'
$record = & $tool $source | ConvertFrom-Json
if ($LASTEXITCODE -ne 0) { throw $record.error }
& $tool --expect $record.sha256 $source
```

`dwg_audit` 验证文件头和 SHA-256。退出码 0 表示取得或匹配指纹，2 表示参数错误，3 表示源文件错误，4 表示摘要不同，5 表示输出失败。数据库语义由 ODA 重新读取后独立检查。

## 许可与开发纪律

采用 `type(scope): 中文摘要` 分步提交，私有制品留在忽略的 `3rd/`、`build/`。商用、企业内分发、运行库与第三方脚本接口的授权均需单独确认。当前版本没有生产安装包。

This application incorporates Open Design Alliance software pursuant to a license agreement with Open Design Alliance.
Open Design Alliance Copyright (C) 2002-2026 by Open Design Alliance. All rights reserved.
