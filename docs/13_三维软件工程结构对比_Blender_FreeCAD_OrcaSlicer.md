# 13　三维软件工程结构对比报告

## 1. 报告目的

本文是设计参考，用于帮助 Agent-CAD 选择工程结构。它不描述 Agent-CAD 的当前接口，也不替代 `00/01/10`。

## 2. 三个项目的定位

| 项目 | 核心定位 | 最值得借鉴的部分 |
| --- | --- | --- |
| Blender | 通用三维创作软件 | 数据块、RNA/Python 反射、操作符和依赖图 |
| FreeCAD | 参数化机械 CAD | App/Gui 分离、DocumentObject、属性系统和 Workbench |
| OrcaSlicer | 以切片流程为中心的制造软件 | 配置、预设、流水线和面向制造的任务组织 |
| Agent-CAD | 可编程二维/三维 CAD 宿主 | 工程文档事务、统一 Python/插件/AI 操作目录 |

## 3. 通用分层

成熟三维工程软件通常需要以下边界：

```text
Application / UI
        ↓
Interaction / Command / Workbench
        ↓
Document / Object / Feature / Transaction
        ↓
Geometry Kernel / Topology / Meshing
        ↓
Storage / Exchange / Diagnostics
```

Python、插件和 AI 应位于交互层与文档层之间，通过稳定的操作 API 访问数据。它们不应直接持有内核对象的生命周期。

## 4. 对 Agent-CAD 的启示

### 4.1 借鉴 Blender

- 用稳定的公开操作目录描述可调用能力。
- 用数据对象和属性元数据减少 UI、Python、AI 的重复定义。
- 为依赖关系和刷新建立明确的模型版本概念。

### 4.2 借鉴 FreeCAD

- 逐步建立 Document、对象属性和特征历史。
- 让 GUI 只负责交互，核心模型可以被脚本、测试和批处理复用。
- 将工作台或业务插件定义成可发现的能力集合。

### 4.3 借鉴 OrcaSlicer

- 配置、预设和知识规则要版本化。
- 长流程使用可观察的阶段状态和失败重试。
- 将制造业务规则与几何内核分开。

## 5. 不宜直接照搬

- Blender 的全局数据和依赖图复杂度很高，Agent-CAD 应先建立局部可验证的文档版本和操作注册表。
- FreeCAD 的完整参数化对象体系需要较大投入，不能用简单属性字典代替全部特征历史。
- OrcaSlicer 的切片模型和配置流程不能直接当作 CAD 文档模型。

## 6. Agent-CAD 推荐结构

```mermaid
flowchart TB
    UI["Qt UI / Canvas"] --> Command["Command / Python / Plugin / AI"]
    Command --> Document["Document / Feature / Transaction"]
    Document --> Kernel["OCCT Geometry / Topology"]
    Document --> Storage["Project / STEP / Diagnostics"]
    Command --> Registry["Operation Registry"]
    Registry --> Python["Python SDK"]
    Registry --> Agent["AI Tool Catalog"]
```

当前工程已经具备 `core / commands / occt / app / python / assistant / storage` 的基本边界。下一步应优先强化特征对象、参数依赖、模型刷新和装配数据，而不是继续把几何逻辑放进 UI。

## 7. 一个完整功能的判断标准

以“创建带孔安装板”为例，一个企业级功能应同时具备：

1. 命令入口和参数校验。
2. OCCT 几何创建和有效性检查。
3. 一次事务和可预测撤销。
4. 视口预览、拾取和属性显示。
5. Python SDK 和类型提示。
6. 插件或 AI 操作目录元数据。
7. 保存重开和 STEP 交换验证。
8. 失败诊断、测试和文档调用树。

## 8. 结论

Agent-CAD 适合采用“FreeCAD 式文档与特征边界、Blender 式可编程操作目录、制造软件式配置和规则管理”的组合。实现时按模块边界逐步建设，不直接复制任何一个项目的全部复杂度。

## 9. 参考入口

- Blender：数据块、RNA、Operator 和 Dependency Graph 文档。
- FreeCAD：App/Gui、DocumentObject、Property 和 Workbench 文档。
- OrcaSlicer：配置、预设和切片流水线源码。
- Agent-CAD：`docs/00`、`docs/01`、`docs/10` 和 `docs/12`。
