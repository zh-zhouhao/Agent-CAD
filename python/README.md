# Python 二次开发入口

本目录是 Agent-CAD 的 Python SDK、脚本和插件代码。宿主启动时嵌入 CPython，公开模块为 `cad`。实现依赖宿主内置的 `_cad_native`，不能直接在系统 Python 中完成 CAD 绘图。

## 1. 推荐阅读

1. [Python 控制台](../docs/05_Python交互控制台.md)
2. [二维 Python 接口](../docs/04_二维绘图编辑与Python接口.md)
3. [插件与脚本案例](../docs/08_Python插件与脚本案例.md)
4. [三维 Python 接口](../docs/10_三维实体建模与Python接口.md)
5. [动态操作注册表](../docs/14_AI助手工具注册与源码调用链.md)

类型提示见 [`cad/__init__.pyi`](cad/__init__.pyi)。

## 2. 目录结构

```text
cad/          公开 SDK、控制台、宿主分派、录制和 AI 工具
examples/     可直接从宿主运行的脚本
plugins/      plugin.json、命令和业务操作
```

## 3. 最小示例

```python
import cad

doc = cad.context.active_document
with doc.transaction("定位孔"):
    doc.layers.ensure("HOLES")
    hole = cad.draw.circle((25, 40), 6, layer="HOLES")
    hole.radius = 5

cad.ops.execute("ZOOM_EXTENTS")
```

## 4. 案例索引

| 场景 | 入口 |
| --- | --- |
| 三维安装板 | [`examples/mounting_plate_3d.py`](examples/mounting_plate_3d.py) |
| 二维工程图 | [`examples/dimensioned_plate.py`](examples/dimensioned_plate.py) |
| 阶梯轴 | [`examples/stepped_shaft.py`](examples/stepped_shaft.py) |
| 图纸检查 | [`examples/check_geometry.py`](examples/check_geometry.py) |
| 法兰命令 | [`plugins/flange/plugin.json`](plugins/flange/plugin.json) |
| 孔位表 | [`plugins/hole_tools/plugin.json`](plugins/hole_tools/plugin.json) |
| 录制模板 | [`plugins/recording_PLATE4/plugin.json`](plugins/recording_PLATE4/plugin.json) |

## 5. 命令和操作

```python
import cad

@cad.command("ADD_HOLE", description="创建定位孔")
def add_hole():
    with cad.context.active_document.transaction("创建孔"):
        cad.draw.circle((20, 20), 5)
```

需要直接出现在 AI 工具目录中的能力使用 `@cad.operation`。SDK、插件和 AI 的注册规则见 [动态操作注册表](../docs/14_AI助手工具注册与源码调用链.md)。

```python
for item in cad.operations.catalog(ai_only=True):
    print(item["name"], item["source"])
```

## 6. 运行边界

- Python 脚本在宿主 UI 线程同步执行。
- 文档和实体代理只在当前宿主调用上下文有效。
- 图纸修改必须经过 SDK 或 `cad.ops`，不要直接修改内部对象。
- Python 不是安全沙箱，只运行可信脚本。
- 打开、关闭、保存文档由宿主界面负责。
