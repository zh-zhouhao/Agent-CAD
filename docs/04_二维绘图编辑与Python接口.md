# 04　二维绘图、编辑与 Python 接口

## 1. 文档范围

本文覆盖二维几何、编辑命令、图层、正交和对象捕捉，并说明它们怎样对应 Python SDK。标注、文字、块和工程图集中在 `07`。

## 2. 基本绘图

| 几何 | CAD 命令 | Python |
| --- | --- | --- |
| 直线 | `LINE` | `cad.draw.line(start, end, layer=...)` |
| 圆 | `CIRCLE` | `cad.draw.circle(center, radius, layer=...)` |
| 圆弧 | `ARC` | `cad.draw.arc(start, through, end, layer=...)` |
| 多段线 | `PLINE` | `cad.draw.polyline(points, closed=False, layer=...)` |
| 矩形 | `RECTANG` | `cad.draw.rectangle(first, second, layer=...)` |

```python
import cad

with cad.context.active_document.transaction("二维轮廓"):
    cad.draw.line((0, 0), (100, 0), layer="轮廓")
    cad.draw.circle((50, 30), 15, layer="孔")
    cad.draw.arc((0, 0), (20, 20), (40, 0), layer="轮廓")
```

绘图函数返回实体代理。实体句柄只在当前图纸上下文中使用，跨图脚本不要保存旧句柄。

## 3. 编辑命令

| 命令 | 用途 | Python 示例 |
| --- | --- | --- |
| `MOVE` | 移动选集 | `cad.ops.execute("MOVE", entities=items, delta=(10, 0))` |
| `COPY` | 复制选集 | `cad.ops.execute("COPY", entities=items, delta=(20, 0))` |
| `ROTATE` | 绕基点旋转 | `cad.ops.execute("ROTATE", entities=items, base=(0, 0), angle=90)` |
| `OFFSET` | 生成偏移曲线 | `cad.ops.execute("OFFSET", entities=items, distance=5)` |
| `TRIM` | 按边界修剪 | `cad.ops.execute("TRIM", cutting=boundary, targets=items)` |
| `EXTEND` | 延伸到边界 | `cad.ops.execute("EXTEND", boundary=boundary, targets=items)` |
| `FILLET` | 二维曲线圆角 | `cad.ops.execute("FILLET", first=a, second=b, radius=3)` |
| `MIRROR` | 关于两点镜像 | `cad.ops.execute("MIRROR", entities=items, first=(0,0), second=(0,100))` |
| `ARRAYRECT` | 矩形阵列 | `cad.ops.execute("ARRAYRECT", entities=items, rows=2, columns=3, dx=20, dy=15)` |
| `ARRAYPOLAR` | 环形阵列 | `cad.ops.execute("ARRAYPOLAR", entities=items, center=(0,0), count=6, angle=360)` |

编辑操作返回状态、修改数量和结果实体。需要组合多个编辑时放进同一个 `doc.transaction()`，这样用户可以一次撤销。

## 4. 图层

```python
doc = cad.context.active_document
layer = doc.layers.ensure("零件")
if layer.locked or not layer.visible:
    raise ValueError("当前图层不可写")

with doc.transaction("按层绘图"):
    cad.draw.rectangle((0, 0), (120, 80), layer=layer.name)
```

图层可以查询名称、显隐和锁定状态。图层锁定或隐藏时，写入应在执行前失败，不能由 Python 属性赋值绕过保护。

## 5. 正交和对象捕捉

- `F8` 切换正交绘制。
- `F9` 切换对象捕捉。
- `cad.snap.nearest(point, tolerance=...)` 查询最近的有效点。
- `cad.snap.orthogonal(base, cursor)` 将光标投影到水平或垂直方向。

捕捉索引从当前已提交场景建立。视图移动不会改变模型坐标，捕捉容差按图纸单位解释。

## 6. 编辑调用链

```text
CAD 命令或 Python
└─ commands::input / _cad_native
   └─ 生成 Edit
      └─ Session::apply
         └─ Document::atomic
            ├─ 参数和图层检查
            ├─ 计算新曲线
            ├─ 提交模型快照
            └─ 通知 Canvas 和 Workspace
```

预览类操作可以先调用 `Document::previewCurve()`，只生成临时几何，不分配句柄，也不生成撤销记录。

## 7. 常见边界

- 当前二维编辑以平面图元为主，不自动把二维曲线转换为三维实体。
- `TRIM`、`EXTEND`、`FILLET` 对相交关系和有效半径有要求，失败时整批编辑回滚。
- Python 脚本和插件同步运行于宿主线程，耗时操作会阻塞界面。
- 对象代理适用于当前执行上下文。跨图回放应通过录制模板或重新查询几何条件匹配对象。
