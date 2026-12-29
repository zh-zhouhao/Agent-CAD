# 01　工程结构与 OCCT 开发指南

## 1. 文档范围

本文面向 C++ 开发者，说明从编辑请求到 OCCT 文档、视口和文件发布的边界。桌面操作请看 `02/03`，三维功能使用请看 `10`。

## 2. 分层和依赖方向

```mermaid
flowchart LR
    App["app\nQt 工作区"] --> Commands["commands\nSession 与编辑批次"]
    App -. 动态加载 .-> Python["python\nCPython 宿主"]
    App --> Assistant["assistant\nAgent Runtime"]
    Commands --> Drafting["cad_drafting\n绘图计划"]
    Drafting --> Core["core\n值对象与几何"]
    Commands --> OCCT["occt\nDocument 与实体"]
    Python --> Core
    Python --> Drafting
    OCCT --> Storage["storage\n文件发布"]
    OCCT --> Core
```

| 层 | 责任 | 不能做什么 |
| --- | --- | --- |
| `coding/core` | 定义跨模块值类型、编辑请求和快照 | 不创建 Qt 窗口，不直接管理文件 |
| `coding/storage` | 管理文件来源、暂存、备份和发布 | 不解释图纸几何和拓扑 |
| `coding/occt` | 管理模型、拓扑、事务、撤销、视口和 STEP | 不解析用户命令，不依赖 Python |
| `coding/commands` | 把命令参数变成编辑请求，维护选集和当前层 | 不持有 UI 控件 |
| `coding/python` | 把 C++ 能力暴露给 Python，分派宿主请求 | 不绕过文档事务 |
| `coding/assistant` | 管理模型协议、多轮调用和工具元数据 | 不直接访问 OCCT 数据库 |
| `coding/app` | 组合各层，处理用户输入和面板状态 | 不在界面层复制几何算法 |

## 3. 一张图的对象关系

```text
Workspace
└─ Canvas
   ├─ Session              选集、当前层、命令状态
   ├─ Document             模型、事务、撤销/重做、文件状态
   │  ├─ pending            当前事务的暂存编辑
   │  └─ Scene              已提交、供视口读取的快照
   └─ Viewport             相机、投影、拾取和临时隐藏
```

`Document` 拥有模型和历史。`Viewport` 只订阅已提交场景，不能修改文档。二维和三维取景分别保存在画布状态中，不写入图纸事务。

## 4. 事务边界

`Document::atomic()` 在第一次写入时创建暂存版本。回调成功后发布新场景并生成一条撤销记录，回调抛出异常或编辑失败时丢弃暂存版本。

```cpp
document.atomic([&] {
    document.apply({addBox, cutHole, movePart});
});
```

实现新编辑时需要同时考虑：

1. 参数验证是否发生在写入前。
2. 多个编辑是否应当作为一个撤销单元。
3. 中途失败是否能恢复到进入事务前的场景。
4. 提交后视口和选集是否收到刷新通知。
5. 保存重开后是否仍能得到相同的拓扑和属性。

## 5. 从命令到实体

以 `BOX` 为例：

```text
Canvas::execute("BOX ...")
└─ commands::input::modeling
   └─ 生成 AddSolid{Box}
      └─ Session::apply
         └─ Document::atomic
            └─ occt/solids.cpp
               ├─ 创建 OCCT 形体
               ├─ 检查有效性和包围盒
               └─ 写入模型快照
```

布尔运算、实体检查和 STEP 交换都应在 `coding/occt` 内完成，命令层只负责把用户输入转换为明确的业务请求。

## 6. 从鼠标到编辑提交

```text
Qt 输入事件
└─ Canvas
   ├─ canvas_navigation.cpp 处理相机
   ├─ snap_index.cpp         计算捕捉点
   └─ move_gesture.cpp       生成移动预览和最终 Edit
      └─ Session::apply
         └─ Document::atomic
```

旋转、平移和缩放只改变相机。拖动实体才创建编辑事务。按 `Esc` 取消手势时不得产生模型版本和撤销记录。

## 7. 文件安全

| 操作 | 入口 | 结果 |
| --- | --- | --- |
| 打开 | `Document::open` | 读取工程、备份或 STEP，原来源只读保护 |
| 另存为 | `Document::saveAs` | 绑定新的工作文件 |
| 保存 | `Document::save` | 暂存、重开校验、生成旧版本备份后替换 |
| 保存副本 | `Document::saveCopy` | 写出独立副本，不改变当前保存点 |
| 导出 STEP | `Document::exportStep` | 只导出封闭三维实体，并回读检查 |

完整工程使用 `.agcad`。STEP 不包含图层、二维图元、文字、块和撤销历史。

## 8. 构建后的验证

```powershell
cmake --preset vs2022-x64-release
cmake --build --preset vs2022-x64-release
ctest --preset vs2022-x64-release --output-on-failure
```

修改 OCCT 或事务时重点检查：

- `coding/occt/tests/document_test.cpp`
- `coding/occt/tests/project_test.cpp`
- `coding/occt/tests/viewport_test.cpp`
- `coding/app/tests/spatial_interaction_test.cpp`
- `coding/app/tests/examples_test.cpp`

修改 C++/Python 边界时还要检查 `coding/python/contract_test.cpp` 和 `coding/app/tests/assistant_test.cpp`。
