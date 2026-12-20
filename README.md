# PythonOda

基于 ODA Drawings 的 Windows 桌面 CAD，使用 Qt 5 Widgets 和 Qt Advanced Docking System 构建可停靠工作区。核心与桌面层采用 Abseil，按需加载 CPython 和 pybind11。当前是本机技术评估版本。外部打开的 DWG 受原件保护。先另存为新工作图，本次会话即可连续保存并保留上一版备份。请在自有样图上评估，不要分发试用组件。操作流程、恢复办法和实测边界见 [宿主操作与验证记录](docs/02_宿主操作与验证记录.md)。

**工作区操作**　拖动图层、属性或命令行的标题可改变停靠位置。关闭后可在“视图”菜单找回，Ctrl+9 直接唤起命令行。F7 控制栅格和 XY 方向，F9 单独控制对象捕捉。详见 [工程工作区操作与界面架构](docs/03_工程工作区操作与界面架构.md)。

## 在已配置的开发机上运行

1. 双击 [start_python_cad.bat](build_tools/start_python_cad.bat)。仅使用原生 CAD 可双击 [start_cad.bat](build_tools/start_cad.bat)。启动脚本检查登记的运行库并为当前进程准备依赖路径。直接从资源管理器双击构建目录里的 exe 可能找不到 DLL。
2. 在工具栏点“插件”，再点“加载清单”，选择 [四孔板清单](python/plugins/plate/plugin.json)，关闭插件管理器。
3. 在底部命令栏输入 `PLATE` 并回车。预期为 160 × 90 的轮廓、4 个半径为 5 的孔，以及每个孔的十字中心线。点选圆周查看圆心、半径、法向与图层。
4. 点“保存副本”，指定新的 DWG 文件。再点“打开”检查副本。保存副本保持当前工作路径和修改标记。切回原标签，输入 `UNDO` 一次撤销整板，`REDO` 恢复。
5. 点“运行脚本”选择 [inspect_current.py](python/examples/inspect_current.py)，在底部查看模型空间统计。更多示例见 [Python 开发说明](python/README.md)。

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

在仓库根目录使用 PowerShell 7、VS2022 的 C++ 桌面工作负载、Windows SDK、CMake 3.25 及以上版本和 Git。脚本预设另需 x64 CPython 3.13 的解释器、开发头文件与导入库。使用试用包请按本机评估条件运行 Release，避免附加调试器。

```powershell
git submodule update --init --recursive
# 本机开发包已经登记。新设备应先按 package_tools/zhpkg/README.md 在许可范围内登记。
$preset = 'vs2022-x64-oda-python-release'
.\build_tools\cmake_configure.bat $preset
.\build_tools\cmake_build.bat $preset
.\build_tools\cmake_test.bat $preset
.\build_tools\Start-Oda.ps1 -WithPython
```

| 预设 | 用途 |
| --- | --- |
| `vs2022-x64-debug`、`vs2022-x64-release`、`vs2022-x64-relwithdebinfo` | 不加载 ODA，构建核心值类型、文件保护、包检查、`dwg_audit` 和基础测试 |
| `vs2022-x64-oda-release` | Qt/C++ 宿主与真实 ODA 集成测试，不加载脚本模块 |
| `vs2022-x64-oda-python-release` | 原生能力、可选解释器 DLL、公开 `cad` 包和脚本插件测试 |

生成的解决方案位于 `build/x64-windows-md-zh/out/<预设>/PythonOda.sln`。同一目录下的 `Testing/Temporary/LastTest.log` 包含内部 GoogleTest 用例。`app/` 保存界面截图和本次测试生成的独立 DWG。`build/acceptance/2026-12-20-ui/` 是本机留存的工作区截图、样图与测试记录，清理构建目录前可自行保留生成物。

## 源码阅读顺序

| 文件或目录 | 重点 |
| --- | --- |
| [构建入口](coding/CMakeLists.txt) 和 [包工具](package_tools) | 沿用 ZhFramework 的 vcpkg 子模块、清单基线和 `x64-windows-md-zh`。原工程业务代码未移入 |
| [ODA 登记](package_tools/zhpkg/README.md) | 原地登记、运行库校验、配置隔离 |
| [运行时](coding/oda/src/runtime.cpp)、[文档](coding/oda/src/drawing.cpp)、[编辑](coding/oda/src/editing.cpp) | 初始化、数据库所有权、读写与事务撤销 |
| [核心](coding/core) 和 [文件保护](coding/storage) | 空间几何、快照差异、原件保护、基线与备份 |
| [停靠布局](coding/app/workspace_docks.cpp)、[面板](coding/app/workspace_panels.cpp)、[动作](coding/app/workspace_actions.cpp) | ADS 持久化、面板交互、Abseil 动作注册与状态联动 |
| [界面绘制](coding/app/ui) | 深色主题、高 DPI 矢量图标、模型栅格与方向标记 |
| [工作图和设置](coding/app/workspace_files.cpp)、[恢复目录](coding/app/recovery.cpp) | 工作路径、保存点、正常关闭和异常退出 |
| [捕捉](coding/app/snap_index.cpp) | 逻辑像素索引、端点和圆心 |
| [视口](coding/oda/src/viewport.cpp) 和 [画布](coding/app/canvas.cpp) | ODA WinBitmap、投影、平移缩放、拾取与预览 |
| [会话](coding/commands/src/session.cpp) 和 [主窗口](coding/app/workspace.cpp) | 文档级选择、精确输入、命令、交互、关闭确认 |
| [脚本调度](coding/app/script_controller.cpp)、[绑定](coding/python/engine.cpp)、[Python 包](python/cad) | 解释器、GIL、短期对象代理、注册和失败处理 |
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
