# Agent-CAD

![Agent-CAD](docs/assets/readme/agent-cad.png)

Agent-CAD 是一个面向工程设计的可编程桌面 CAD 平台。项目以 Qt 5 构建桌面工作区，以 Open CASCADE 处理三维实体，以 CPython 和 pybind11 提供 Python 二次开发能力，并将绘图录制、插件和 AI 助手接入同一套文档事务。

> 当前说明对应 `main-occt` 技术预览分支。工程文件为 `.agcad`，三维交换格式为 STEP。

## 1. 项目能力

| 能力 | 当前范围 |
| --- | --- |
| 二维制图 | 直线、圆、圆弧、多段线、矩形、图层、文字、尺寸、块、镜像、阵列、偏移、修剪、延伸、圆角 |
| 三维建模 | 长方体、圆柱、球体、二维轮廓拉伸、布尔并交差、移动、复制、缩放、绕轴旋转、实体检查和 STEP 导出 |
| 视图交互 | 二维与三维模式切换，画布内部右键环绕、中键平移、滚轮缩放、标准视图、着色和线框 |
| Python 平台 | 独立 Python 控制台、脚本执行、类型提示、插件加载、同步 CAD 命令和统一操作注册表 |
| 绘图录制 | 录制手工绘图，生成 Python 模板，提取插入点 `X/Y`、长度 `W` 和高度 `H`，支持回放和插件发布 |
| AI 助手 | 模型网关、多轮工具调用、图纸查询、几何检查、修改预览、人工确认、知识库规则和结果复核 |

## 2. 快速体验

### 2.1 运行宿主

先完成[源码构建](#3-源码构建)，再运行：

```powershell
.\build_tools\start_cad.bat
```

首次建议按下面的顺序体验：

1. 使用 CAD 命令栏输入 `RECTANG 0,0 120,80`，再输入 `EXTRUDE 10`。
2. 切换到三维模式，在画布内按住右键拖动旋转视角。
3. 打开 Python 控制台，运行[三维安装板案例](python/examples/mounting_plate_3d.py)。
4. 打开 AI 助手，在设置中配置模型网关，输入“画一个球，球心 50,30,20，半径 15”，确认预览后执行。

### 2.2 Python 绘图

按 `Ctrl+Shift+P` 打开独立 Python 控制台。单行按 `Enter`，多行编辑区按 `Ctrl+Enter`。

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

### 2.3 录制和 AI

- `Ctrl+Shift+M` 打开绘图录制器。录制完成后可预览、调整 `X/Y/W/H`、导出 `.py` 或发布为插件命令。
- `Ctrl+Shift+I` 打开 AI 助手。模型只负责理解任务和选择工具，宿主负责权限、预览、确认、事务提交和复核。
- Python SDK、插件和 AI 工具共用动态操作注册表，因此新增公开能力只维护一份参数定义。

## 3. 源码构建

### 3.1 环境

- Windows x64
- Visual Studio 2022，包含 MSVC v143 和 Windows SDK
- CMake 3.25 或更高版本
- PowerShell 7
- CPython 3.13 x64，包含头文件和导入库
- Git，能够初始化仓库子模块

vcpkg 在首次配置时安装 OCCT、Qt 5、Qt Advanced Docking System 和 pybind11 头文件。默认启用测试，同时安装 GoogleTest。

### 3.2 构建命令

在仓库根目录执行：

```powershell
git submodule update --init --recursive
.\build_tools\cmake_configure.bat
.\build_tools\cmake_build.bat
.\build_tools\cmake_test.bat
```

默认使用 `vs2022-x64-release`。调试版本：

```powershell
.\build_tools\cmake_configure.bat vs2022-x64-debug
.\build_tools\cmake_build.bat vs2022-x64-debug
.\build_tools\cmake_test.bat vs2022-x64-debug
```

依赖缓存、预设、端口和常见故障见 [`package_tools/README.md`](package_tools/README.md)。

## 4. 工程结构

```text
coding/core       跨模块值类型、编辑数据、空间几何和快照
coding/storage    文件身份、暂存、备份和安全替换
coding/occt       文档、TopoDS 实体、事务历史、视口和 STEP
coding/commands   原生命令、选集、当前层和编辑批次
coding/python     CPython 嵌入、pybind11 绑定和宿主回调
coding/assistant  模型协议、网关请求、多轮运行时和工具目录
coding/app        Qt 工作区、画布、停靠面板、脚本、录制器和助手
python/cad        Python SDK、控制台、插件接口和操作注册表
python/plugins    业务插件
python/examples   可运行脚本案例
knowledge         AI 助手随程序加载的二维孔位检查规则和维护说明
docs              操作指南、工程架构、开发文档和面试知识库
```

原生命令的调用路径是 `app → commands → occt`。`coding/occt` 封装 Open CASCADE，使用 `core` 的编辑数据和 `storage` 的文件发布能力。工作区动态加载 `cad_python.dll`，并负责把 AI 助手的工具调用交给脚本控制器。脚本与原生命令共用宿主的文档事务。

## 5. 文档入口

推荐按以下顺序阅读：

1. [文档导航与工程总览](docs/00_工程总览与代码调用树.md)
2. [工程结构与 OCCT 开发指南](docs/01_工程结构与OCCT开发指南.md)
3. [宿主操作与工作区](docs/02_宿主操作与验证记录.md) · [工作区与界面架构](docs/03_工程工作区操作与界面架构.md)
4. [二维绘图](docs/04_二维绘图编辑与Python接口.md) · [三维建模](docs/10_三维实体建模与Python接口.md)
5. [Python 控制台](docs/05_Python交互控制台.md) · [插件案例](docs/08_Python插件与脚本案例.md)
6. [绘图录制](docs/06_绘图录制与Python模板.md) · [AI 助手](docs/09_CAD内置AI助手与知识库.md) · [孔位规则维护](knowledge/README.md)
7. [AI 操作注册和调用树](docs/14_AI助手工具注册与源码调用链.md)
8. [构建路线](docs/12_三维CAD功能缺口与建设路线.md) · [三维软件结构对比](docs/13_三维软件工程结构对比_Blender_FreeCAD_OrcaSlicer.md)
9. [项目面试知识库](docs/15_项目面试知识库.md)

## 6. 操作预览

| Python 控制台 | 绘图录制器 |
| --- | --- |
| ![Python 控制台](docs/assets/readme/python-console.gif) | ![绘图录制器](docs/assets/readme/drawing-recorder.gif) |

| 插件工作流 | AI 助手 |
| --- | --- |
| ![插件工作流](docs/assets/readme/flange-workflow.gif) | ![AI 助手](docs/assets/readme/ai-assistant.gif) |

## 7. 当前边界

- `.agcad` 保存完整工程内容，STEP 只保存三维实体。
- 当前分支没有 DWG/DXF 读写，也没有完整的装配约束、参数化特征历史和工程图联动。
- Python 脚本在宿主 UI 线程同步执行，运行耗时任务会阻塞界面。脚本拥有当前用户权限，不是安全沙箱。
- AI 修改图纸前必须经过预览和人工确认。网络请求、外部文件和 Python 全局状态不参与图纸事务回滚。

## 8. 许可证与第三方组件

发布或分发前，请分别核对 Qt、Qt Advanced Docking System、Open CASCADE、CPython、pybind11 和其他第三方组件的许可证。OCCT 的许可证文本随 vcpkg 安装目录提供。本仓库当前没有声明独立的项目许可证。
