# 13　三维软件工程结构对比报告：Blender、FreeCAD、OrcaSlicer 与 Agent-CAD

> 编写日期：2026 年 12 月 22 日  
> 适用对象：Agent-CAD 三维 CAD 宿主、Python 二次开发平台和后续企业级功能建设  
> 研究对象：Blender、FreeCAD、OrcaSlicer

## 1　报告目的

三维软件的工程结构不能只看有没有一个三维视图。真正决定软件能否长期扩展的部分，通常包括以下内容：

1. 如何保存模型和工程参数。
2. 如何把用户操作转换成命令、事务和历史记录。
3. 如何计算依赖关系和更新结果。
4. 如何把模型交给视口、渲染器、导出器和脚本系统。
5. 如何支持插件、工作台、Python 和外部自动化。
6. 如何让 GUI、无界面批处理和测试共用同一套业务核心。
7. 如何处理大模型、长时间计算、失败回滚和版本兼容。

Blender、FreeCAD 和 OrcaSlicer 都是成熟的 C++ 桌面软件，但它们解决的问题不同：

- Blender 是通用的三维内容创作平台，重心是场景、动画、材质、节点、渲染和资产。
- FreeCAD 是参数化 CAD 平台，重心是文档对象、几何特征、依赖关系、工作台和工程建模。
- OrcaSlicer 是面向 3D 打印的制造软件，重心是模型准备、配置管理、切片流水线、G-code、打印机和网络设备。

Agent-CAD 目标是做可编程的三维 CAD 宿主，当前方向更接近 FreeCAD 的参数化 CAD 核心，同时借鉴 Blender 的脚本和依赖图思想，以及 OrcaSlicer 的流水线、配置和自动化实践。

---

## 2　三维软件的通用工程分层

一个能够长期维护的三维软件，通常可以按下面的层次组织。

~~~mermaid
flowchart TB
    UI["桌面 UI<br/>菜单、工具栏、停靠窗口、属性面板"]
    Interaction["交互层<br/>鼠标、键盘、选择、捕捉、手柄、任务面板"]
    Command["命令层<br/>命令注册、参数解析、事务、撤销重做"]
    Feature["业务特征层<br/>拉伸、孔、圆角、阵列、装配、标注"]
    Document["文档模型层<br/>对象、属性、层级、依赖、历史、选择集"]
    Evaluation["计算与评估层<br/>依赖图、重算、缓存、预览、异步任务"]
    Kernel["几何内核层<br/>B-Rep、网格、布尔、曲线曲面、碰撞"]
    View["视口与显示层<br/>相机、拾取、着色、线框、选择高亮"]
    IO["文件与交换层<br/>工程文件、STEP、STL、DXF、PDF、版本迁移"]
    Script["脚本与插件层<br/>Python、宏、插件、AI 工具调用"]
    Tests["测试与构建层<br/>单元测试、集成测试、样图、性能测试"]

    UI --> Interaction
    Interaction --> Command
    Command --> Feature
    Feature --> Document
    Document --> Evaluation
    Evaluation --> Kernel
    Document --> View
    View --> Kernel
    Document --> IO
    Command --> Script
    Script --> Command
    Tests --> UI
    Tests --> Command
    Tests --> Feature
    Tests --> IO
~~~

### 2.1　每一层解决什么问题

| 层次 | 主要职责 | 白话理解 | 常见错误 |
| --- | --- | --- | --- |
| 桌面 UI | 显示窗口、菜单、属性、日志和状态 | 用户看到的应用界面 | 把几何计算直接写进按钮回调 |
| 交互层 | 鼠标、键盘、捕捉、拖动、框选、预览 | 用户正在画什么、选什么 | 预览数据直接写进正式模型 |
| 命令层 | 命令注册、参数、事务、撤销和重做 | 把“画圆”变成可重复执行的操作 | 鼠标命令、Python 命令和菜单命令各写一套 |
| 特征层 | 具体业务能力 | 孔、拉伸、倒角、阵列、装配 | 只有直接结果，没有可编辑参数 |
| 文档模型 | 工程对象、属性、层级、依赖 | 图纸里有哪些对象，它们怎么关联 | 只保存最终网格，无法继续编辑 |
| 评估层 | 重算、依赖更新、缓存和异步计算 | 改了板长后，孔和倒角跟着更新 | 每次修改都全量重算 |
| 几何内核 | 拓扑和几何计算 | 真正计算实体、曲面、交线和布尔 | UI 或脚本直接操作内核对象 |
| 视口显示 | 投影、渲染、拾取和高亮 | 把模型画到屏幕上 | 显示缓存反过来成为业务数据 |
| 文件交换 | 保存、读取、导入、导出和升级 | 关闭软件后还能继续工作 | 新版本打不开旧项目 |
| 脚本插件 | Python、宏、外部扩展和 AI 工具 | 用户可以写代码扩展软件 | 插件绕过事务，破坏历史和文件一致性 |
| 测试构建 | 编译、回归、性能和发布 | 每次修改都能证明没有破坏旧功能 | 只验证程序能启动 |

### 2.2　推荐的依赖方向

依赖关系应尽量从上层指向下层：

~~~text
UI
  ↓
交互与命令
  ↓
业务特征
  ↓
文档模型与依赖图
  ↓
几何内核、网格、文件和设备服务
~~~

脚本、AI 和测试应调用命令层或业务层。它们可以复用同一套事务和校验逻辑，避免出现菜单能用、Python 不能用、AI 又是另一套逻辑的情况。

---

## 3　Blender 的工程结构

### 3.1　Blender 的定位

Blender 是一个通用三维内容创作系统。它的核心对象包括场景、对象、网格、曲线、材质、灯光、相机、动画数据、节点和集合。

它的工程结构长期围绕三个问题演进：

1. 如何保存大量不同类型的数据。
2. 如何在动画、约束、修改器和驱动器作用下得到当前可显示结果。
3. 如何让 C/C++、Python、UI、渲染器和插件访问同一份数据。

Blender 的代码目录中，source/blender/editors 负责大量编辑器和操作，source/blender/makesdna 保存文件中的数据结构定义，source/blender/makesrna 提供高层属性和运行时访问，source/blender/depsgraph 处理依赖图，source/blender/draw 和渲染相关模块负责显示和渲染。

### 3.2　Blender 的主要分层

~~~mermaid
flowchart TB
    BlenderUI["Editors / Window Manager<br/>3D View、Outliner、Properties、Timeline"]
    Operators["Operators<br/>bpy.ops 与界面按钮的操作入口"]
    RNA["RNA<br/>属性、类型、元数据、Python 访问"]
    DNA["DNA<br/>保存到 .blend 的结构化数据"]
    Depsgraph["Dependency Graph<br/>动画、约束、修改器和关系评估"]
    Evaluated["Evaluated Data<br/>评估后的对象、网格和显示结果"]
    Draw["Draw / Render<br/>视口显示、EEVEE、Cycles"]
    Python["Python bpy<br/>脚本、插件、工具和 UI"]
    File["Blend File<br/>项目数据、场景、动画、材质和资产"]

    BlenderUI --> Operators
    BlenderUI --> RNA
    Operators --> RNA
    Python --> Operators
    Python --> RNA
    RNA --> DNA
    DNA --> File
    DNA --> Depsgraph
    Depsgraph --> Evaluated
    Evaluated --> Draw
    RNA --> BlenderUI
~~~

### 3.3　DNA、RNA 和依赖图

#### DNA

DNA 描述可以写入 .blend 文件的底层数据结构。它更接近文件格式和基础内存结构。

白话例子：

~~~text
Mesh 里有哪些顶点、边和面
Object 里有哪些位置、旋转和缩放
Scene 里有哪些对象
~~~

DNA 的优点是数据结构清晰、可保存、可恢复和可做版本兼容。它的缺点是直接暴露给用户和 UI 不够方便，属性说明、单位、权限和更新回调都需要额外系统。

#### RNA

RNA 在 DNA 之上提供更高层的类型和属性访问。它可以描述属性名称和类型、UI 显示名称、单位、数值范围、枚举值、getter 和 setter、修改后的更新回调，以及 Python 访问方式。

~~~python
bpy.data.objects["Cube"].location.x = 20
~~~

这个语句背后不只是修改一个 C++ 成员。RNA 可以知道 location 是三维向量，x 是一个可编辑属性，修改后需要通知依赖图、视口和动画系统。

#### Dependency Graph

依赖图负责回答“哪个数据变了，哪些结果需要更新”。

~~~text
修改 Modifier 的厚度
    ↓
重新生成评估网格
    ↓
更新对象包围盒
    ↓
更新视口
    ↓
更新渲染结果
~~~

Blender 的依赖图会对原始数据的副本进行评估。原始数据用于保存和编辑，评估结果用于显示、渲染和导出。这种方式可以让不同视口、不同渲染状态和后台任务使用不同的评估结果。

### 3.4　Blender 的命令与 UI 关系

Blender 的界面操作通常由 Operator 触发。Operator 负责接收上下文和参数、检查当前模式和选集、执行数据修改、写入撤销历史，以及通知依赖图和界面刷新。

Python 可以调用同一类 Operator：

~~~python
bpy.ops.mesh.primitive_cube_add(size=2)
bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
~~~

用户从菜单点击和脚本调用的基础操作可以共用入口。复杂工具仍可能包含大量上下文约束，例如当前编辑模式、活动对象、活动区域和选区类型。

### 3.5　Blender 的插件和 Python

Blender 的 Python 主要有三类用途：

| 用途 | 例子 | 特点 |
| --- | --- | --- |
| 直接访问数据 | 修改对象、网格、材质和场景 | 类似数据库式访问 |
| 调用操作 | bpy.ops | 依赖上下文和当前选择 |
| 扩展界面 | 注册 Panel、Operator、菜单和属性 | 可以做完整插件 |

Blender 的优势是 Python API 覆盖范围广，UI 和数据都可以扩展。它的代价是 API 需要同时处理 RNA 属性访问和 Operator 上下文，学习成本较高。

### 3.6　Blender 的工程特点

| 特点 | 说明 |
| --- | --- |
| 数据中心化 | 大量功能围绕统一数据块和场景数据组织 |
| 评估与原始数据分离 | 原始数据用于保存和编辑，评估数据用于显示和渲染 |
| API 元数据丰富 | RNA 同时支持 UI、Python、动画和属性系统 |
| 操作系统复杂 | 同一操作可能受到模式、选区、活动区域和上下文影响 |
| 适合通用三维 | 网格、动画、渲染、节点和资产都在同一平台内 |
| 扩展能力强 | Python 插件可以扩展命令、界面、数据处理和批处理 |
| 维护成本高 | 模块数量多，历史兼容和全局状态较复杂 |

---

## 4　FreeCAD 的工程结构

### 4.1　FreeCAD 的定位

FreeCAD 是参数化 CAD 平台。它的核心思想是“文档对象带参数，参数之间有关系，修改输入后重新计算结果”。

FreeCAD 的架构可以概括为：

- Base，提供通用基础设施。
- App，提供文档、属性、链接、依赖和持久化。
- Gui，提供命令、视图、选择、控件和工作台基础设施。
- Mod/<Module>/App，提供模块的业务对象和计算。
- Mod/<Module>/Gui，提供模块的界面、命令和视图提供者。

### 4.2　FreeCAD 的主要分层

~~~mermaid
flowchart TB
    Base["Base<br/>向量、单位、矩阵、异常、通用工具"]
    App["App<br/>Document、DocumentObject、Property、Link、Recompute"]
    Part["Part / PartDesign / Sketcher<br/>几何特征、草图、约束、B-Rep"]
    Gui["Gui<br/>选择、命令、视图、工作台、任务面板"]
    ViewProvider["ViewProvider<br/>把 App 对象转换为显示对象"]
    Coin["Coin3D / 3D View<br/>场景图和视口显示"]
    Python["Python<br/>FreeCAD API、宏、工作台和控制台"]
    File["FCStd<br/>文档对象、属性、形体和资源"]

    Base --> App
    App --> Part
    App --> Python
    App --> File
    Part --> Gui
    Gui --> ViewProvider
    ViewProvider --> Coin
    Python --> App
    Python --> Gui
~~~

### 4.3　App 和 Gui 分离

这是 FreeCAD 最值得借鉴的设计之一。

App 层可以运行在无界面环境中，负责文档、文档对象、属性、对象之间的链接、依赖关系、几何计算、重算、文件保存和 Python 业务接口。

Gui 层负责菜单和工具栏、任务面板、选择系统、3D 视图、ViewProvider、工作台、鼠标交互和 GUI 命令。

白话例子：

~~~text
PartDesign::Feature 在 App 中代表一个具有 Shape 属性的特征
ViewProviderPartDesign 在 Gui 中负责把它画出来
用户双击属性时修改 App 对象
App 重算后，Gui 刷新 ViewProvider
~~~

这样，命令行、批处理、服务器和桌面 GUI 可以共享同一套业务数据。

### 4.4　DocumentObject 和 Property

FreeCAD 的文档不是单纯的实体列表。文档中保存一组带类型和属性的对象。

例如一个 Pad 特征可能包含：

~~~text
Profile      依赖的草图
Length       拉伸长度
Midplane     是否以草图平面对称
Reversed     是否反向
Shape        计算后的实体形体
~~~

其中 Shape 是结果，其他属性是输入和选项。对象之间通过 Link 建立关系。

白话例子：

~~~text
草图矩形 → Pad 拉伸 → Fillet 圆角 → Hole 孔 → Array 阵列
~~~

用户修改草图长度后，后面的特征可以按依赖顺序重算。

### 4.5　Workbench 和模块

FreeCAD 的 Workbench 是面向工作流程的功能集合。一个工作台通常包含 App 业务对象、Gui 命令、工具栏和菜单、任务面板、视图提供者、Python 初始化文件、图标资源和测试。

典型工作台包括 Part、Part Design、Sketcher、Draft、TechDraw 和 Path。

白话例子：

~~~text
Part Design 工作台
    草图
    拉伸
    旋转
    孔
    圆角
    倒角
    阵列
~~~

工作台解决的是让一组相关功能在界面和代码上形成一个可装配的业务模块。

### 4.6　FreeCAD 的 Python 和宏

FreeCAD 的 Python 可以创建文档、创建对象、修改属性、调用几何功能、访问选择集、操作 GUI、创建工作台和记录宏。

FreeCAD 的一个重要特点是界面操作可以生成 Python 命令。用户可以先用 GUI 完成一次操作，再查看控制台中的命令，之后把命令整理成脚本。

### 4.7　FreeCAD 的工程特点

| 特点 | 说明 |
| --- | --- |
| 参数化文档 | 对象保存输入参数和依赖关系 |
| App/Gui 清晰分离 | 无界面计算和桌面交互可以分开 |
| Workbench 模块化 | 功能按专业领域拆成模块 |
| OCCT 深度集成 | Part 和 PartDesign 使用 B-Rep 几何 |
| Python 覆盖范围大 | 模块、对象、属性、命令和 GUI 都可访问 |
| 适合机械 CAD | 特征建模、草图、约束、工程图和工作台完整 |
| 维护难度集中在依赖图 | 特征链、循环依赖、重算顺序和兼容性需要长期维护 |
| 外部工作台灵活 | Python 工作台容易分发和试验 |

---

## 5　OrcaSlicer 的工程结构

### 5.1　OrcaSlicer 的定位

OrcaSlicer 的中心目标是把三维模型转换成可打印的路径和 G-code，并管理打印配置、材料、设备和网络打印流程。

它的核心对象不是通用 CAD 特征，而是导入的网格模型、打印盘和模型实例、打印配置、材料和打印机预设、切片过程中的中间结构、生成的路径和 G-code，以及打印机、云端或本地设备连接。

### 5.2　OrcaSlicer 的主要分层

~~~mermaid
flowchart TB
    GUI["slic3r/GUI<br/>Plater、设置、预览、设备和打印面板"]
    Scene["Model / Plater Scene<br/>模型实例、打印盘、选中对象、布局"]
    Config["PrintConfig / Presets<br/>打印机、材料、工艺和用户配置"]
    Core["libslic3r<br/>几何、网格、格式、配置、算法和数据结构"]
    FFF["fff_print<br/>FFF 切片流水线"]
    SLA["sla_print<br/>SLA 支撑、底座和光固化流水线"]
    GCode["G-code<br/>路径、挤出、速度、支撑和耗材"]
    Utils["slic3r/Utils<br/>设备、网络、插件、序列化和系统工具"]
    Plugin["Python Plugin System<br/>能力注册、权限和后处理插件"]
    CAD["CAD Design<br/>参数化草图、设计命令和 CAD GUI"]
    Device["PrintHost / Printer<br/>局域网、USB、云端和打印任务"]

    GUI --> Scene
    GUI --> Config
    Scene --> Core
    Config --> Core
    Core --> FFF
    Core --> SLA
    FFF --> GCode
    SLA --> GCode
    GUI --> Utils
    Utils --> Device
    GUI --> Plugin
    Plugin --> Core
    GUI --> CAD
    CAD --> Core
~~~

### 5.3　核心库和切片流水线

OrcaSlicer 将大量通用计算放在 libslic3r。其测试分为几何、网格、文件格式、配置、算法和数据结构测试，FFF 流程测试，以及 SLA 支撑和底座计算测试。

白话例子：

~~~text
导入 STL
    ↓
修复网格
    ↓
摆放模型
    ↓
读取打印机、材料和工艺预设
    ↓
生成层
    ↓
生成外墙、填充、支撑和旅行路径
    ↓
生成 G-code
    ↓
预览、保存、发送到打印机
~~~

每一步都有输入和输出。这样可以独立测试网格修复、路径生成和 G-code 输出，也便于在长时间计算时显示进度。

### 5.4　配置和预设系统

OrcaSlicer 的业务高度依赖配置。配置内容包括打印机、喷嘴、材料、层高、壁数、填充、支撑、速度、温度、冷却和打印机连接方式。

配置并非普通的散落变量，而是由配置键、类型、默认值、范围、预设和覆盖关系共同管理。

白话例子：

~~~text
同一个模型
    使用 0.2 mm 层高和 PLA
    与使用 0.12 mm 层高和 PETG
会得到完全不同的路径、时间和材料消耗
~~~

对 Agent-CAD 而言，这种参数配置集中管理的方式适合借鉴到建模参数、单位、规则和 AI 知识库中。

### 5.5　插件和权限

OrcaSlicer 的插件系统围绕能力注册、插件包、权限、配置和后处理流程组织。插件可以参与切片流水线或提供特定能力。插件系统还包含 Python 桥接、审计和安装状态。

这类设计对 Agent-CAD 有一个重要启示：

~~~text
插件声明需要的能力
宿主根据能力、权限和当前上下文决定是否允许执行
插件通过事务提交修改
失败时由宿主回滚插件本次写入
~~~

例如插件声明读取当前选集、创建二维圆和读取图层，宿主可以只授权这些能力。

### 5.6　OrcaSlicer 的 CAD Design 模块

OrcaSlicer 已经出现参数化 Design 功能。其 CAD 脚本说明把参数化 Design tab 的逻辑放在 src/libslic3r/CAD/，GUI 逻辑放在 src/slic3r/GUI/CAD/。这说明它采用了与 FreeCAD 类似的核心逻辑和界面逻辑分离方式，同时把 CAD 功能限制在一个可选模块中。

它还通过生成器维护 CAD 操作表，并用应用 MCP 服务驱动 Design 命令进行验证。这个方向与 Agent-CAD 的 AI 调用 CAD 命令非常接近。

### 5.7　OrcaSlicer 的工程特点

| 特点 | 说明 |
| --- | --- |
| 流水线明确 | 从模型、配置到 G-code，每个阶段都可以单独验证 |
| 配置中心化 | 打印机、材料和工艺通过预设管理 |
| 长任务明显 | 切片、预览和发送任务需要进度、取消和错误恢复 |
| 设备集成深入 | 网络、USB、打印主机和云端服务属于重要模块 |
| 插件能力受控 | Python 插件围绕能力、权限和后处理扩展 |
| CAD 不是最初核心 | CAD Design 是可选能力，与打印流程共存 |
| 更重视制造结果 | 几何计算最终要服务于路径和设备执行 |

---

## 6　三者的工程结构对比

### 6.1　总体定位对比

| 对比项 | Blender | FreeCAD | OrcaSlicer |
| --- | --- | --- | --- |
| 软件类型 | 通用三维内容创作平台 | 参数化机械 CAD 平台 | 3D 打印准备与制造平台 |
| 核心数据 | 场景、对象、网格、材质、动画、节点 | 文档对象、属性、特征、草图、拓扑 | 网格、打印盘、实例、配置、路径和设备 |
| 核心计算 | 依赖图、修改器、动画、渲染评估 | 参数重算、特征依赖、B-Rep 建模 | 网格处理、分层、路径规划、G-code |
| 几何重点 | 网格和通用场景 | B-Rep、曲线曲面和参数特征 | 三角网格和切片几何 |
| 工程文件 | .blend | .FCStd | 项目、配置、模型和打印任务相关文件 |
| UI 组织 | 编辑器、区域、上下文和工作区 | 工作台、任务面板、属性和树 | Plater、设置、预览、设备和打印面板 |
| 扩展方式 | Python、Operator、RNA、插件 | Workbench、Python、C++ 模块 | Python 插件、后处理、MCP 和可选 CAD |
| 适合学习的重点 | 依赖图和统一脚本 API | App/Gui、对象属性和工作台 | 配置、流水线、插件权限和异步任务 |

### 6.2　数据模型对比

| 项目 | Blender | FreeCAD | OrcaSlicer |
| --- | --- | --- | --- |
| 基础对象 | ID 数据块、Object、Mesh、Scene | DocumentObject、Property、Shape、Link | Model、ModelObject、Instance、Print、Config |
| 是否保存参数 | 保存大量场景和对象数据 | 强调保存特征输入参数和依赖 | 保存模型布局、打印配置和预设 |
| 是否有依赖评估 | 有 Depsgraph | 有对象重算和特征依赖 | 有流水线阶段和配置驱动计算 |
| 结果数据 | 评估对象、生成网格、渲染数据 | Shape、视图提供者、工程图结果 | 分层结果、路径、G-code、预览 |
| 修改方式 | 属性、Operator、编辑模式 | 修改 Property 后重算 | 修改配置、布局或模型后重新切片 |
| 白话例子 | 改 Modifier 参数，显示网格更新 | 改 Pad 长度，后续圆角重算 | 改层高，整份 G-code 重算 |

### 6.3　命令、事务和撤销对比

| 项目 | Blender | FreeCAD | OrcaSlicer |
| --- | --- | --- | --- |
| 操作入口 | Operator、工具、编辑模式 | Command、Workbench、任务面板 | GUI action、配置修改、切片任务 |
| 历史方式 | Undo step、编辑模式操作和数据状态 | 文档事务和对象属性变化 | 配置修改、模型编辑和任务状态 |
| 参数化强度 | 通用对象和修改器强 | 特征链和参数对象强 | 打印配置强，通用 CAD 特征较弱 |
| 失败处理 | Operator 取消、上下文检查 | 重算失败、事务和对象状态 | 切片失败、任务取消和错误报告 |
| Python 复用 | bpy.ops 和 RNA | App、对象属性、命令和 GUI | Python 插件和工具能力 |
| 适合借鉴 | 统一 Operator 和 RNA 属性 | 文档事务和特征重算 | 长任务、取消和阶段性结果 |

### 6.4　UI 和视口对比

| 项目 | Blender | FreeCAD | OrcaSlicer |
| --- | --- | --- | --- |
| UI 基本单元 | Editor、Area、Region、Workspace | Main View、Workbench、Task Panel、Combo View | Plater、Tab、设置面板、预览和设备面板 |
| 模型树 | Outliner | Tree View | 模型对象和打印盘对象树 |
| 属性编辑 | Properties Editor、RNA | Property Editor、DocumentObject Property | 配置面板、预设和打印选项 |
| 视口 | 3D View、Draw、渲染引擎 | Coin3D/Open Inventor 视图 | 3D 场景、切片层预览和路径预览 |
| 拾取对象 | 对象、顶点、边、面、元素模式 | 对象、面、边、顶点和工作台工具 | 模型、实例、面板对象和路径 |
| 交互上下文 | 复杂，依赖模式、区域和活动对象 | 依赖工作台、选择和任务面板 | 依赖当前页面、打印状态和配置 |
| 白话理解 | 一个窗口里可以有很多专业编辑器 | 换工作台相当于换一套 CAD 工具箱 | 同一模型在摆盘、切片预览和设备页面有不同交互 |

### 6.5　脚本和插件对比

| 项目 | Blender | FreeCAD | OrcaSlicer |
| --- | --- | --- | --- |
| Python API | bpy.data、bpy.ops、RNA、UI API | 文档对象、属性、几何、GUI 和工作台 | Python 插件、后处理和工具能力 |
| 插件形态 | Python addon、C/C++ 扩展 | Python/C++ Workbench、模块 | Python package、能力和后处理插件 |
| API 设计 | 数据访问和操作调用并存 | 文档对象和属性访问很强 | 能力注册、配置和流程扩展 |
| 操作录制 | Operator、宏和 Python 控制台 | 控制台输出和宏 | 更偏向配置、任务和脚本工具 |
| 权限模型 | 依赖脚本执行环境和用户信任 | 以本地插件和 Python 为主 | 插件能力、安装状态和权限更明确 |
| 对 Agent-CAD 的启发 | 操作和属性都要有稳定 API | 每个特征必须有 App 和 Gui 入口 | AI 工具应调用受控能力，并且可验证 |

---

## 7　用三个白话例子理解差异

### 7.1　例子一：把方块高度从 10 改成 20

#### Blender

~~~text
用户选择 Cube
    ↓
修改对象缩放或网格尺寸
    ↓
Operator / RNA 写入对象或网格数据
    ↓
依赖图重新评估
    ↓
视口更新
~~~

如果方块后面还有修改器、动画或约束，依赖图会继续更新相关结果。

#### FreeCAD

~~~text
用户找到 Box 或 Pad
    ↓
修改 Length、Width 或 Height 属性
    ↓
文档重算
    ↓
依赖该对象的特征按顺序重算
    ↓
视图提供者刷新
~~~

如果后面有圆角、孔和阵列，这些特征可以继续依赖新的尺寸。

#### OrcaSlicer

~~~text
用户修改模型缩放
    ↓
打印盘中的实例尺寸改变
    ↓
重新判断摆放和打印区域
    ↓
需要时重新切片
    ↓
生成新的层和 G-code
~~~

OrcaSlicer 关注的是打印结果是否改变，模型本身通常是导入网格和实例。

#### Agent-CAD 应采用的方式

Agent-CAD 如果只有修改实体包围盒，操作简单，但无法保证孔径、圆角和阵列参数保持设计关系。后续应引入特征参数对象：

~~~text
板材特征
    长度 = 120
    宽度 = 80
    厚度 = 10

孔特征
    直径 = 12
    边距 = 12
    阵列 = 2 × 2
~~~

修改板材长度后，孔的位置可以按边距重新计算。

### 7.2　例子二：用户说“给这块板的四个边倒角 2 mm”

#### Blender

可能通过 Bevel Modifier 或编辑模式执行。Modifier 作为数据的一部分，参数修改后由依赖图生成评估网格。

#### FreeCAD

通常会选择边，创建 PartDesign Fillet 或 Chamfer 特征。该特征保存边引用和半径，前序模型变化后需要重新计算引用是否仍然有效。

#### OrcaSlicer

传统切片流程不会把它当成 CAD 特征。一般需要在外部 CAD 或网格工具中完成，或者使用新的 Design 模块创建几何。

#### Agent-CAD 应采用的方式

推荐流程：

~~~text
选择边
    ↓
读取边的临时拓扑索引和几何条件
    ↓
输入半径或倒角距离
    ↓
生成预览 B-Rep
    ↓
用户确认
    ↓
创建 FilletFeature 或 ChamferFeature
    ↓
一次事务提交
    ↓
更新视口、属性、撤销和 Python
~~~

这里的关键是保存特征和参数，而不是只保存一次布尔结果。否则用户下一次修改板材尺寸时，倒角无法稳定重算。

### 7.3　例子三：用户说“检查孔位，不符合规范的自动修改并生成孔位表”

#### Blender

需要通过 Python 读取场景和网格，自己定义孔识别规则、尺寸规则和结果报告。Blender 的通用性强，但机械 CAD 语义需要插件补充。

#### FreeCAD

可以读取参数化对象、草图约束、孔特征和工程图对象。如果孔位是通过特征建模生成的，检查结果可以关联到特征和参数。

#### OrcaSlicer

可以通过模型检查、切片分析、打印配置和 G-code 结果进行制造检查。它关注打印可行性和制造结果。

#### Agent-CAD 应采用的方式

建议让 AI 负责理解意图和组织步骤，几何检查由本地工具完成：

~~~text
用户请求
    ↓
AI 识别任务：检查孔位
    ↓
本地读取圆、圆柱面、孔特征和坐标
    ↓
知识库读取孔径、边距和孔间距规则
    ↓
生成违规项和修改方案
    ↓
用户确认
    ↓
Python 工具调用孔特征修改命令
    ↓
重新检查
    ↓
生成孔位表
~~~

模型不直接计算几何，也不直接拼接内核对象。它调用有输入校验、权限和事务的工具。

---

## 8　三者的实现方式差异

### 8.1　Blender 的实现重点

Blender 采用统一数据系统、属性元数据、依赖图和操作系统的组合：

~~~text
数据块
    ↓
RNA 属性访问
    ↓
Operator 修改
    ↓
Depsgraph 评估
    ↓
Draw / Render 显示
~~~

适合场景：

- 多种数据类型共存。
- 动画和时间轴不断改变数据。
- 多个视图需要不同评估结果。
- 渲染器需要读取评估后的场景。
- Python 需要访问大量内部数据。

维护重点：

- 数据结构和文件兼容。
- RNA 属性定义。
- 依赖图更新范围。
- 多线程和评估缓存。
- Operator 上下文。

### 8.2　FreeCAD 的实现重点

FreeCAD 采用文档对象、属性、依赖关系和工作台的组合：

~~~text
DocumentObject
    ↓
Property 和 Link
    ↓
Recompute
    ↓
Shape
    ↓
ViewProvider
    ↓
3D View
~~~

适合场景：

- 设计意图需要保存。
- 特征链需要反复编辑。
- 草图和实体之间有依赖关系。
- 不同专业功能可以通过工作台扩展。
- 无界面批处理和 GUI 需要共用业务核心。

维护重点：

- 对象和属性的兼容。
- 依赖图重算。
- 特征引用的稳定性。
- App 和 Gui 的边界。
- Workbench 模块之间的依赖方向。

### 8.3　OrcaSlicer 的实现重点

OrcaSlicer 采用模型与配置、多阶段制造流水线、GUI 预览和设备服务的组合：

~~~text
Model + Preset
    ↓
Geometry Preparation
    ↓
FFF / SLA Print Pipeline
    ↓
Path Planning
    ↓
G-code
    ↓
Preview / Device / Cloud
~~~

适合场景：

- 每次计算包含明确阶段。
- 配置对结果影响很大。
- 计算时间较长，需要取消和进度。
- 结果需要发送到外部设备。
- 插件需要参与制造流程。

维护重点：

- 配置和预设兼容。
- 切片阶段之间的数据协议。
- 大模型性能。
- 后台任务和取消。
- 设备通信失败恢复。
- 插件权限和版本匹配。

---

## 9　Agent-CAD 的现有结构与三个项目的关系

Agent-CAD 当前已经具备以下基础分层：

| Agent-CAD 模块 | 当前职责 | 对应参考项目 |
| --- | --- | --- |
| coding/core | 坐标、几何、编辑类型、模型快照 | FreeCAD Base、Blender 基础类型 |
| coding/occt | Document、Model、TopoDS、布尔、视口、STEP | FreeCAD Part/App、Blender 数据和视口的部分职责 |
| coding/commands | 命令解析、Session、选择集、历史和录制 | Blender Operator、FreeCAD Command |
| coding/app | Qt 工作区、画布、停靠窗口和交互 | Blender Editors、FreeCAD Gui |
| coding/python、python/cad | CPython、pybind11、SDK 和插件 | Blender bpy、FreeCAD Python |
| coding/assistant、knowledge | AI 网关、规则和工具调用 | OrcaSlicer MCP/Plugin、Agent 工具系统 |
| coding/storage | 文件保护、保存、备份和恢复 | FreeCAD 文档保存、制造软件项目管理 |
| python/examples、python/plugins | 脚本、案例和业务插件 | Blender Add-on、FreeCAD Workbench |

当前 Agent-CAD 更接近下面的组合：

~~~text
FreeCAD 的 CAD 文档和 OCCT 思路
    +
Blender 的 Python 原生扩展和操作调用
    +
OrcaSlicer 的配置、流水线和 AI 工具调用方式
~~~

目前最需要补齐的部分是参数化特征和依赖评估。当前直接实体编辑、布尔和 STEP 交换已经能形成可用的三维宿主，但用户修改尺寸后，孔、圆角、阵列和工程图之间还不能像成熟参数化 CAD 一样自动保持关系。

---

## 10　Agent-CAD 推荐的企业级目录结构

下面的结构适合在现有工程基础上继续扩展。目录名称可以保持现有风格，重点是明确职责和依赖方向。

~~~text
Agent-CAD/
├─ coding/
│  ├─ core/
│  │  ├─ geometry/                 # 点、向量、坐标系、单位和容差
│  │  ├─ model/                    # 通用模型对象、句柄、属性和值类型
│  │  ├─ transaction/              # 事务、撤销、重做和变更通知
│  │  └─ selection/                # 选择集、子形状引用和选择过滤
│  │
│  ├─ document/
│  │  ├─ document/                 # 文档生命周期和对象容器
│  │  ├─ object/                   # 文档对象、属性和链接
│  │  ├─ feature/                  # 特征基类和特征状态
│  │  ├─ dependency/               # 依赖图和重算顺序
│  │  └─ history/                  # 特征历史和版本信息
│  │
│  ├─ kernel/
│  │  ├─ occt/                     # OCCT B-Rep、曲线、曲面和布尔
│  │  ├─ mesh/                     # 三角网格、网格检查和显示缓存
│  │  └─ measurement/              # 面积、体积、间距、质量和拓扑查询
│  │
│  ├─ features/
│  │  ├─ sketch/                   # 草图、约束和工作平面
│  │  ├─ primitive/                # 盒、圆柱、球等基本体
│  │  ├─ extrusion/                # 拉伸、旋转和扫掠
│  │  ├─ boolean/                  # 并集、差集、交集
│  │  ├─ hole/                     # 通孔、盲孔、沉孔
│  │  ├─ fillet/                   # 三维圆角
│  │  ├─ chamfer/                  # 三维倒角
│  │  ├─ pattern/                  # 线性阵列和环形阵列
│  │  └─ assembly/                 # 装配、实例和约束
│  │
│  ├─ commands/
│  │  ├─ registry/                 # 命令注册和命令元数据
│  │  ├─ handlers/                 # 命令执行和参数校验
│  │  ├─ input/                    # 文本命令、点选和交互输入
│  │  └─ recording/                # 操作录制、脚本和模板
│  │
│  ├─ viewport/
│  │  ├─ camera/                   # 相机、标准视图和导航
│  │  ├─ rendering/                # 着色、线框、消隐和网格
│  │  ├─ picking/                  # 实体、面、边、顶点拾取
│  │  └─ overlays/                 # 选集、尺寸、捕捉、轴柄和预览
│  │
│  ├─ io/
│  │  ├─ project/                  # Agent-CAD 工程文件
│  │  ├─ step/                     # STEP 导入导出
│  │  ├─ dxf/                      # DXF 导入导出
│  │  ├─ dwg/                      # DWG 适配层或授权模块
│  │  └─ drawing/                  # 工程图、PDF 和图像输出
│  │
│  ├─ python/
│  │  ├─ runtime/                  # CPython 生命周期和线程边界
│  │  ├─ bindings/                 # pybind11 类型和函数绑定
│  │  ├─ sdk/                      # 稳定的 cad Python API
│  │  └─ plugin/                   # 插件发现、版本、权限和生命周期
│  │
│  ├─ assistant/
│  │  ├─ protocol/                 # 网关协议和流式消息
│  │  ├─ workflow/                 # 多步任务和状态机
│  │  ├─ tools/                    # 读图、测量、建模和检查工具
│  │  └─ knowledge/                # 规则、规范和来源引用
│  │
│  ├─ app/
│  │  ├─ shell/                    # 主窗口、菜单和应用生命周期
│  │  ├─ workspace/                # 工作区、停靠面板和多文档
│  │  ├─ canvas/                   # 画布和交互控制器
│  │  ├─ panels/                   # 属性、命令、Python、AI 和历史面板
│  │  └─ themes/                   # 主题、图标和样式
│  │
│  └─ tests/
│     ├─ unit/
│     ├─ integration/
│     ├─ interaction/
│     ├─ python/
│     ├─ examples/
│     └─ performance/
│
├─ python/
│  ├─ cad/                         # 用户可见 SDK
│  ├─ examples/                    # 示例脚本
│  ├─ plugins/                     # 业务插件
│  └─ tests/                       # Python API 测试
│
├─ docs/
├─ knowledge/
├─ package_tools/
└─ build_tools/
~~~

### 10.1　为什么要把 Document、Feature 和 Kernel 分开

白话例子：

~~~text
Document
    保存“这个工程有一个孔特征”

Feature
    保存“孔径 12，深度 8，位置距离边缘 15”

Kernel
    根据这些参数生成真正的 TopoDS_Shape
~~~

如果三者混在一起，后续会出现这些问题：

- Python 只能看到内核结果，读不到设计参数。
- AI 只能靠几何猜孔，无法直接读取孔特征。
- 修改板材尺寸后，无法可靠地重新生成孔。
- 文件中只能保存最终形体，无法恢复设计历史。
- 圆角、阵列和工程图之间没有稳定的依赖关系。

### 10.2　为什么要把 Viewport 单独分开

视口只是模型的一个观察结果。它需要缓存三角网格、深度、颜色、选择命中、高亮、辅助线和当前相机。这些数据可以随时重建。

文档和特征则需要保证历史、参数和工程文件一致。把视口缓存独立出来，可以避免为了刷新屏幕而修改工程数据。

### 10.3　为什么要建立命令注册表

命令注册表应记录：

~~~text
命令名
显示名称
参数定义
选择要求
支持的工作模式
Python 是否可调用
是否可录制
是否修改文档
是否允许 AI 调用
权限要求
撤销名称
~~~

例如：

~~~text
FILLET
    选择要求：至少一条三维边
    参数：半径
    工作模式：三维
    是否修改：是
    是否可撤销：是
    Python：cad.features.fillet(...)
    AI：允许在用户确认后调用
~~~

这样菜单、命令行、Python、录制器和 AI 可以读取同一份定义。

---

## 11　Agent-CAD 与三个项目的借鉴优先级

### 11.1　优先借鉴 Blender

| 借鉴内容 | 具体落地 |
| --- | --- |
| 评估结果和原始数据分离 | Document 保存特征参数，Evaluation 生成 OCCT 结果 |
| RNA 式属性元数据 | 统一描述属性名称、类型、单位、范围、默认值和编辑权限 |
| 操作统一入口 | 菜单、命令行、Python、录制和 AI 都调用同一命令 |
| 依赖图 | 修改草图、板材和孔参数后只重算受影响特征 |
| Python API 一致 | 数据读取、命令调用和 UI 扩展使用稳定命名 |

### 11.2　优先借鉴 FreeCAD

| 借鉴内容 | 具体落地 |
| --- | --- |
| App/Gui 分离 | 几何和文档逻辑不依赖 Qt，GUI 只负责交互和显示 |
| DocumentObject | 文档保存对象、属性、链接和结果 |
| Workbench | 机械建模、工程图、装配和审图分别组织 |
| ViewProvider 思路 | 每个特征提供自己的显示、选择和属性展示 |
| Python 工作台 | 复杂业务先用 Python 快速实现，再把性能热点下沉到 C++ |

### 11.3　优先借鉴 OrcaSlicer

| 借鉴内容 | 具体落地 |
| --- | --- |
| 阶段化流水线 | 读图、分析、生成方案、预览、确认、执行和复核分成阶段 |
| 配置与预设 | 单位、建模默认值、企业规范和 AI 参数集中管理 |
| 长任务控制 | 布尔、阵列、导入、工程图和 AI 任务支持进度、取消和失败恢复 |
| 插件能力和权限 | 插件声明可用能力，宿主控制访问范围 |
| MCP 和自动化验证 | AI 调用工具后用本地规则和几何结果验证，而不是只相信模型文本 |

---

## 12　不建议直接照搬的部分

### 12.1　不建议直接复制 Blender 的全局复杂度

Blender 的通用场景、动画、节点、渲染和资产系统规模非常大。Agent-CAD 目前主要需要机械实体和工程图，直接引入同等规模的全局数据系统会增加维护成本。

可以借鉴数据和评估结果分离、RNA 式属性元数据、依赖图，以及 Operator 和 Python 统一入口。

暂时不需要复制动画时间系统、通用节点系统、多种渲染器的完整抽象，以及面向角色和影视资产的场景能力。

### 12.2　不建议直接复制 FreeCAD 的所有模块边界

FreeCAD 的历史模块很多，部分模块之间存在复杂依赖。Agent-CAD 应先稳定少数核心模块，再扩展工作台。

建议先建立：

~~~text
Core
Document
OCCT Kernel
Commands
Viewport
Python
Drafting
Modeling
Assistant
~~~

之后再拆分 Sketcher、PartDesign、Assembly、TechDraw 和 Inspection。

### 12.3　不建议把 OrcaSlicer 的切片模型当作 CAD 文档模型

OrcaSlicer 的切片结果是面向制造路径的中间结果。它适合管理配置和流水线，无法直接替代 CAD 特征历史。

Agent-CAD 需要单独保存设计特征参数、特征之间的依赖、拓扑引用、重算状态、错误信息、最终 B-Rep 和显示网格。

---

## 13　Agent-CAD 的推荐建设顺序

### 阶段一　稳定 CAD 宿主核心

目标是让每个入口都使用同一套文档事务。

~~~text
菜单
命令行
Python
绘图录制器
AI 工具
    ↓
Command Registry
    ↓
Command Handler
    ↓
Document Transaction
    ↓
Feature / Kernel
    ↓
Viewport、属性面板和历史
~~~

验收内容：

1. 同一个 BOX 命令可以从菜单、命令行、Python 和 AI 调用。
2. 所有入口产生相同的几何结果。
3. 每次成功修改都可以撤销。
4. 失败时不留下半成品。
5. 录制器可以记录语义参数。
6. AI 工具只能调用已注册的命令。

### 阶段二　建立特征对象和依赖图

建议先实现以下对象：

| 特征 | 主要参数 |
| --- | --- |
| Sketch | 平面、几何、约束 |
| Pad | 草图、长度、方向 |
| Pocket | 草图、深度、方向 |
| Hole | 位置、直径、深度、孔型 |
| Fillet | 边引用、半径 |
| Chamfer | 边引用、距离 |
| Pattern | 基础特征、数量、方向、间距 |
| DatumPlane | 基准面、偏移和方向 |

验收方式：

~~~text
修改草图尺寸
    ↓
Pad 自动重算
    ↓
Pocket 自动重算
    ↓
Fillet 重新检查引用
    ↓
视口和工程图更新
~~~

### 阶段三　完善 Python SDK

Python API 建议分成四层：

~~~python
cad.document       # 文档、对象、事务和选择
cad.geometry       # 点、向量、曲线和测量
cad.features       # 特征创建和参数修改
cad.ops            # 命令调用和视图操作
~~~

示例：

~~~python
import cad

doc = cad.context.active_document

with doc.transaction("创建安装板"):
    sketch = cad.features.sketch.rectangle(
        plane="XY",
        origin=(0, 0),
        width=120,
        height=80,
    )
    pad = cad.features.pad(sketch, length=10)
    holes = cad.features.hole_pattern(
        base=pad,
        diameter=12,
        edge_x=12,
        edge_y=12,
        columns=2,
        rows=2,
    )
~~~

API 需要同时支持属性读取、属性修改、事务、选择、错误定位、特征依赖、只读查询、版本兼容和类型提示。

### 阶段四　扩展工作台和插件

工作台建议按业务领域拆分：

| 工作台 | 功能 |
| --- | --- |
| Drafting | 二维绘图、图层、标注和块 |
| Part | 基本体、拉伸和布尔 |
| Part Design | 草图、孔、圆角、倒角和阵列 |
| Assembly | 装配、实例和干涉 |
| TechDraw | 三视图、剖视图和尺寸 |
| Inspection | 检查、测量、规范和报告 |
| Automation | Python、录制、批处理和模板 |
| AI Assistant | 读图、规则检查、方案和确认执行 |

每个工作台都应包含 App 业务逻辑、Gui 菜单和交互、Python API、文档对象、资源和图标、测试。

### 阶段五　建立 AI Agent 工具链

AI Agent 不应直接操作 OCCT。推荐工具层次如下：

~~~text
自然语言任务
    ↓
任务规划
    ↓
读取图纸工具
    ↓
本地几何查询工具
    ↓
规则检查工具
    ↓
修改方案工具
    ↓
预览工具
    ↓
确认执行工具
    ↓
复核和报告工具
~~~

例如“检查孔位并修改”可以拆成：

~~~text
read_document
find_cylindrical_holes
load_rule
check_hole_spacing
propose_changes
preview_changes
request_confirmation
apply_feature_changes
recheck
export_hole_table
~~~

每个工具需要有输入参数、输出结构、文档版本检查、选择集检查、可修改范围、错误信息、是否需要用户确认，以及是否生成撤销记录。

---

## 14　Agent-CAD 当前工程的具体建议

### 14.1　现有代码适合保留的方向

当前工程已经有较好的基础：

- coding/core 负责通用模型和编辑类型。
- coding/occt 负责 OCCT 文档、几何、视口和 STEP。
- coding/commands 负责命令、选择和录制。
- coding/app 负责 Qt 宿主和交互。
- coding/python 与 python/cad 负责 Python SDK。
- coding/assistant 与 knowledge 负责 AI 和知识库。
- coding/storage 负责文件安全和备份。
- python/examples 与 python/plugins 负责脚本和业务插件。

这些边界符合内核、文档、命令、宿主和脚本分层原则，可以继续演进。

### 14.2　建议优先调整的边界

| 当前建设方向 | 建议 |
| --- | --- |
| coding/occt 同时承载模型和视口 | 后续将文档模型、OCCT 几何和视口缓存逐步拆成独立目标 |
| 直接实体编辑 | 逐步增加 Feature 对象，让直接编辑成为基础操作或兼容入口 |
| 选择集以实体句柄为主 | 增加稳定的子形状引用和失效检测 |
| Python 直接调用宿主回调 | 逐步改为调用命令注册表和特征服务 |
| AI 复用 Python 命令 | 保留 Python 作为执行层，同时增加结构化工具和输入校验 |
| 录制器记录最终编辑 | 逐步记录语义特征，例如 Hole、Fillet 和 Pattern |
| 文件中主要保存几何结果 | 增加特征参数、依赖、版本和重算状态 |

### 14.3　一个企业级功能的完整链路

以三维圆角为例，代码和功能应形成下面的链路：

~~~text
菜单 / 命令行 / Python / AI
    ↓
命令注册表
    ↓
FilletCommand
    ↓
选择验证和参数验证
    ↓
FilletFeature
    ↓
FeatureDependencyGraph
    ↓
OCCT MakeFillet
    ↓
Document Transaction
    ↓
Undo / Redo / Recording
    ↓
Viewport Refresh
    ↓
Property Panel / Python Result / AI Verification
~~~

测试应至少覆盖选择有效边、半径为零、半径过大、选择过期、锁定图层、OCCT 失败、事务回滚、撤销和重做、保存和重新打开、Python 调用、AI 工具调用，以及录制和跨图回放。

---

## 15　结论

Blender、FreeCAD 和 OrcaSlicer 的工程结构分别代表三种成熟路线：

| 路线 | 核心思想 | Agent-CAD 的借鉴价值 |
| --- | --- | --- |
| Blender | 统一数据系统、属性元数据、依赖图和评估结果 | 解决三维场景更新、Python API 和缓存问题 |
| FreeCAD | App/Gui 分离、文档对象、参数特征和 Workbench | 解决参数化 CAD、模块化和无界面计算问题 |
| OrcaSlicer | 配置驱动、阶段流水线、长任务和插件能力 | 解决 AI 工具、配置管理、后台任务和制造扩展问题 |

Agent-CAD 的长期目标应当是：

~~~text
FreeCAD 的参数化 CAD 文档
    +
Blender 的数据访问、依赖评估和 Python 扩展
    +
OrcaSlicer 的配置、流水线、插件能力和自动化验证
    +
OCCT 的 B-Rep 几何内核
~~~

优先级应放在文档对象、特征参数、依赖图和统一命令注册表。三维界面、AI、Python 和插件都建立在这组稳定的业务接口上，后续才能持续扩展圆角、孔、阵列、工程图、装配和智能审图。

---

## 16　参考资料

### Blender

- [Blender Code Layout](https://developer.blender.org/docs/features/code_layout/)
- [Blender Architecture](https://developer.blender.org/docs/features/project_system/architecture/)
- [Blender RNA](https://developer.blender.org/docs/features/core/rna/)
- [Blender Dependency Graph](https://developer.blender.org/docs/features/core/depsgraph/)
- [Blender Navigating the Code](https://developer.blender.org/docs/handbook/new_developers/navigate_code/)
- [Blender Developer FAQ](https://developer.blender.org/docs/handbook/new_developers/faq/)

### FreeCAD

- [FreeCAD Architecture and Integration Guidelines](https://github.com/FreeCAD/FreeCAD/blob/main/contrib/guidelines/architecture.md)
- [The FreeCAD Source Code](https://github.com/FreeCAD/FreeCAD-documentation/blob/main/wiki/The_FreeCAD_source_code.md)
- [FreeCAD Workbench Creation](https://github.com/FreeCAD/FreeCAD-documentation/blob/main/wiki/Workbench_creation.md)
- [FreeCAD Feature List](https://github.com/FreeCAD/FreeCAD-documentation/blob/main/wiki/Feature_list.md)
- [FreeCAD Interface](https://github.com/FreeCAD/FreeCAD-documentation/blob/main/wiki/Interface.md)

### OrcaSlicer

- [OrcaSlicer Design-tab scripts](https://github.com/OrcaSlicer/OrcaSlicer/blob/main/scripts/CAD/README.md)
- [OrcaSlicer Test Suites](https://github.com/OrcaSlicer/OrcaSlicer/wiki/how_to_test)
- [OrcaSlicer Plugin System](https://github.com/OrcaSlicer/OrcaSlicer/wiki/plugin_system)
- [OrcaSlicer CAD feature configuration](https://github.com/OrcaSlicer/OrcaSlicer/blob/main/src/libslic3r/AppConfig.cpp)

### Agent-CAD

- [Agent-CAD 工程结构与 OCCT 开发指南](01_工程结构与OCCT开发指南.md)
- [Agent-CAD 三维 CAD 功能缺口与建设路线](12_三维CAD功能缺口与建设路线.md)
- [Agent-CAD 三维实体建模与 Python 接口](10_三维实体建模与Python接口.md)

