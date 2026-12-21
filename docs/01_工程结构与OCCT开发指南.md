# 01　Agent-CAD 工程结构与 OCCT 开发指南

在 `main-occt` 中，每张图对应一个 `occt::Document`。Open CASCADE 负责三维拓扑、布尔运算、测量、消隐投影与 STEP 交换。二维图元、图层和块由工程自身管理。Qt 工作区、CAD 命令、内嵌 Python、录制器与助手在同一进程中操作这些数据。

建议先运行[四孔安装板脚本](../python/examples/mounting_plate_3d.py)，再从第 3 节跟踪一次拉伸、切孔、提交和保存。构建步骤见[根目录说明](../README.md#build)。

## 1　目录和模块边界

| 目录 | 职责 | 首先阅读 |
| --- | --- | --- |
| `build_tools`、`coding/cmake` | 编译、运行、设置工具链和输出目录 | [预设](../coding/CMakePresets.json) · [启动脚本](../build_tools/Start-Cad.ps1) |
| `package_tools` | vcpkg 清单、共享 overlay 与预编译端口 | [清单](../package_tools/vcpkg.json) · [安装方法](../package_tools/README.md) |
| `coding/core` | 坐标、几何约束、捕捉、编辑数据和模型快照 | [Edit](../coding/core/include/agentcad/core/edit.h) · [ModelSnapshot](../coding/core/include/agentcad/core/model_snapshot.h) |
| `coding/occt` | 原生模型、事务历史、B-Rep、视口、工程和 STEP 编解码 | [Document](../coding/occt/document.cpp) · [Model 与 Scene](../coding/occt/model.h) |
| `coding/storage` | Windows 文件句柄、文件指纹、同卷暂存和备份 | [打开保护](../coding/storage/src/drawing_source_win.cpp) · [安全发布](../coding/storage/src/publish_copy_win.cpp) |
| `coding/commands` | 命令解析、选择集、当前层、历史游标和录制 | [输入](../coding/commands/src/input.cpp) · [Session](../coding/commands/src/session.cpp) |
| `coding/app` | Qt 主窗口、画布、停靠面板、文件对话框、脚本与助手入口 | [应用入口](../coding/app/main.cpp) · [工作区](../coding/app/workspace/workspace.cpp) |
| `coding/python`、`python/cad` | CPython 生命周期、pybind11、公开 Python API 和插件 | [桥接数据](../coding/python/bridge.h) · [绑定](../coding/python/engine.cpp) · [公开包](../python/cad/__init__.py) |
| `coding/assistant`、`knowledge` | 网关协议、规则加载与检索 | [工作流](../coding/app/assistant/workflow.cpp) · [知识库](../knowledge/README.md) |
| `python/examples`、`python/plugins` | 直接运行的脚本和可加载的命令插件 | [案例清单](08_Python插件与脚本案例.md) |
| `tools/project_audit` | 检查工程文件头和原件字节摘要 | [命令行入口](../tools/project_audit/main.cpp) |

自定义端口与三元组统一在 `package_tools/vcpkg-overlay` 子模块中维护。Agent-CAD 使用该仓库的 `agent-cad` 分支维护 `occt-prebuilt`、`pybind11-headers` 等端口。主工程锁定具体提交，构建时无须手动切换子模块分支。后续更新端口时，先在子模块提交并推送，再在主工程提交子模块引用。

`3rd`、`build` 是本机依赖和生成目录。Git 跟踪清单、子模块版本与源码。`cad_occt` 私有链接 `occt-prebuilt::occt-prebuilt`，公开头文件只暴露文档和视口操作。`cad_drafting` 与 `cad_python` 使用核心编辑类型，脚本端无需加载建模头文件。

## 2　每张图由谁管理

```mermaid
flowchart LR
    Canvas["Canvas · 一张图"] --> Session["Session · 选集与保存点"]
    Session --> Doc["Document · 事务与历史"]
    Canvas --> View["Viewport · 相机与拾取"]
    Doc --> Work["pending · 编辑中"]
    Doc --> Scene["Scene · 已提交版本"]
    View --> Scene
    Scene --> Model["Model · 元数据和形体"]
    Doc --> File["原件保护或工作图基线"]
```

1. [Workspace::addDrawing](../coding/app/workspace/workspace.cpp) 先打开或新建文档，再创建画布。读取失败会保留原活动页。
2. [Session](../coding/commands/include/agentcad/commands/session.h) 记录当前层、选集、命令版本和保存点。选集以本图的 64 位句柄标识对象。跨图回放由录制器重新匹配目标。
3. [Document::atomic](../coding/occt/document.cpp) 在第一次写入时复制模型容器。未改变的拓扑可以共享。布尔运算启用非破坏模式，网格化在副本上执行。事务中的脚本可以读取刚写入的几何。
4. 提交时文档把旧版本放入撤销栈，再发布新版本。失败时丢弃待提交版本，已分配的句柄不再复用。撤销和重做切换版本，提交新分支时清空重做栈。
5. [Viewport](../coding/occt/viewport.cpp) 只读取已提交场景。多个视口各有自己的相机和缓存。文档关闭后，仍存活的视口可以显示最后一版模型，文件句柄随文档释放。

## 3　常用操作链路

### 3.1　从输入到切孔

- 在命令栏输入 `BOX 0,0,0 120 80 10`。[命令解析](../coding/commands/src/input.cpp)校验参数并生成 `AddSolid`。`Session::apply` 将编辑交给 [Model::edit](../coding/occt/editing.cpp)。
- [solids.cpp](../coding/occt/solids.cpp) 使用 OCCT 建立拓扑，检查形体有效性、体积和包围盒。几何快照用于属性面板与 Python 查询，原始 `TopoDS_Shape` 留在文档中。
- 输入 `CYLINDER 30,40,-1 6 12`，再加选板材，执行 **三维 → 差集 / 切孔**。选择板材作为主体。结果应保留板材句柄，体积约为 `94 869.03 mm³`。详见[操作步骤](10_三维实体建模与Python接口.md)。
- 切到等轴测并着色。[投影](../coding/occt/viewport.cpp)提取可见边，[着色](../coding/occt/shading.cpp)根据深度确定像素归属。点击孔中心应穿过空洞，不应命中被切去的材料。

### 3.2　从 Python、录制器或助手提交

1. 用户运行脚本或粘贴多行代码。[ScriptController](../coding/app/scripting/script_controller.cpp) 绑定当前画布，把一次执行交给 `Session::runCommand`。模型写入在文档所属线程完成。
2. `cad` 调用宿主提供的编辑回调。提交后录制器保留语义操作，[模板生成器](../python/cad/_recording.py)用局部变量替换本图句柄。失败时清理待录制操作，恢复选集与当前层。
3. 助手读取图纸并提出方案，待确认期间不占用文档事务。确认后由[工作流](../coding/app/assistant/workflow.cpp)复核目标并调用[受支持的 Python 工具](../python/cad/_assistant.py)。见[助手使用指南](09_CAD内置AI助手与知识库.md)。
4. 更新原生模块时同步构建 `Agent-CAD.exe`、`cad_python.dll` 和 `python/cad`。当前工厂符号为 `createCadPythonV8`，插件清单仍用 `api_version = 1`。

### 3.3　工程保存、备份与实体交换

| 目的 | 入口 | 提交前核对 |
| --- | --- | --- |
| 保存完整工程 | `saveAs`、`save`、`saveCopy` → [project.cpp](../coding/occt/project.cpp) | `AGCAD1` 文件头、载荷摘要、图层与句柄、模型几何、块成员及下一可用句柄 |
| 连续保存工作图 | [publishWorkingDrawing](../coding/storage/src/publish_copy_win.cpp) | 对照保存基线检查原文件身份和摘要，替换后核对工作图及 `.bak` 备份 |
| 导出三维实体 | `exportStep` → [step.cpp](../coding/occt/step.cpp) | 对新文件执行 STEP 回读并校验总体积，工作路径和保存点不变 |
| 找回前一版本 | **文件 → 打开 → 工程备份** | 以完整工程校验并打开 `.bak`，核对后另存到新路径 |

[文件操作说明](02_宿主操作与验证记录.md)列出了异常恢复与原件保护规则。STEP 导出包括隐藏图层的实体。完整图纸、文字、图层和块定义请保存在 `.agcad`。

## 4　修改代码后的验证

在仓库根目录打开 PowerShell 7，先按[构建指南](../README.md#build)准备依赖。以下命令分别构建和测试两个配置。

```powershell
foreach ($config in 'release', 'debug') {
    $preset = "vs2022-x64-$config"
    .\build_tools\cmake_configure.bat $preset
    if ($LASTEXITCODE) { throw "配置失败 $preset" }
    .\build_tools\cmake_build.bat $preset
    if ($LASTEXITCODE) { throw "编译失败 $preset" }
    .\build_tools\cmake_test.bat $preset
    if ($LASTEXITCODE) { throw "测试失败 $preset" }
}
```

| 改动 | 优先检查 |
| --- | --- |
| 事务、模型、相机 | [多视口提交、回滚与文件释放](../coding/occt/tests/viewport_test.cpp) · [实体与工程重开](../coding/occt/tests/project_test.cpp) |
| 命令、撤销和保存点 | [会话测试](../coding/commands/tests/session_test.cpp) · [空间操作数顺序](../coding/commands/tests/spatial_command_test.cpp) |
| Python 与界面 | [脚本案例](../coding/app/tests/examples_test.cpp) · [工作区](../coding/app/tests/workspace_test.cpp) · [录制器](../coding/app/tests/recording_test.cpp) |
| 文件保护与恢复 | [原件读取](../coding/storage/tests/drawing_source_test.cpp) · [故障与备份](../coding/storage/tests/publish_copy_test.cpp) |

新增建模能力时，从 `Edit` 的输入与输出约定开始，再实现拓扑运算和失败回滚。若引入新的持久几何类型，应显式规划工程格式版本与旧工程读取测试。最后接入 CAD 命令、Python 和录制回放，分别验证锁层拒绝、撤销重做与保存重开。

## 5　本机验证范围

2026 年 12 月 21 日，Windows x64、MSVC v143、CPython 3.13.1。vcpkg 使用 `x64-windows-md-zh` 和项目清单安装依赖，`occt-prebuilt` 提供 OCCT 7.9.1 双配置库。

| 检查项目 | Release | Debug |
| --- | --- | --- |
| CTest，含常规和 150% 缩放的桌面回归 | 33 / 33 | 33 / 33 |
| 同一次启动打开中文路径下的四孔板工程、STEP、备份和较早版本工程 | 返回 0，四份原件摘要不变 | 返回 0，四份原件摘要不变 |
| 指定不存在的工程 | 返回 2 | 返回 2 |
| `project_audit` 与原件 SHA-256 对照 | 一致 | 一致 |

检查两种配置的导入表，桌面程序使用 `TKernel`、`TKDESTEP`、`TKHLR` 等组件，`cad_python.dll` 加载 `python313.dll` 并导出 `createCadPythonV8`。独立端口测试在 Debug、Release 和 RelWithDebInfo 下完成长方体 STEP 写入与回读，体积均为 24。

端口安装验证使用通过 SHA-512 校验的本机原始 ZIP，启用 `--enforce-port-checks` 后在独立前缀安装，再由主工程从 vcpkg 二进制缓存还原。两份官方归档均核对了发布资产大小和 API 分段响应，本次未完成从空下载缓存开始的全量联网测试。
