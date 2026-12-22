# 07　二维工程制图与 Python 接口

## 1. 文档范围

本文聚焦工程图表达，包括尺寸、文字、块、镜像、阵列、延伸和圆角。基础曲线和图层见 `04`，完整示例见 `08`。

## 2. 标注和文字

常用命令和 Python 入口：

| 功能 | 命令 | Python |
| --- | --- | --- |
| 单行文字 | `TEXT` | `cad.draw.text((0, 0), "孔板", height=5)` |
| 线性标注 | `DIMLINEAR` | `cad.draw.dim_linear((0, 0), (100, 0), (50, 10))` |
| 垂直标注 | `DIMVERTICAL` | `cad.ops.execute("DIMVERTICAL", first=(0,0), second=(0,80), location=(-10,40))` |
| 对齐标注 | `DIMALIGNED` | `cad.draw.dim_aligned(first, second, location)` |
| 半径标注 | `DIMRADIUS` | `cad.draw.dim_radius(center, chord, leader=4)` |
| 直径标注 | `DIMDIAMETER` | `cad.draw.dim_diameter(center, chord, leader=4)` |

文字和标注属于二维图元，写入同样经过图层和事务校验。字高使用图纸单位，标注位置使用世界坐标。

## 3. 块管理

块由定义和插入组成。定义保存几何，插入保存位置、比例和旋转。适合把标题栏、标准件和家具符号做成可复用对象。

```python
doc.blocks.define("孔标记", (0, 0), items)
doc.blocks.insert("孔标记", (100, 50), scale=1.0, rotation=0)
```
开发块功能时要区分“修改块定义”和“修改单个插入”。保存重开需要验证块名冲突、成员数量和插入位置。

## 4. 镜像和阵列

- `MIRROR` 关于两点定义的轴线生成镜像结果。
- `ARRAYRECT` 按行列和间距复制。
- `ARRAYPOLAR` 围绕中心按数量和总角度复制。

```python
cad.ops.execute(
    "ARRAYPOLAR",
    entities=[hole],
    center=(60, 40),
    count=8,
    angle=360,
)
```

阵列是一次编辑批次。任意一个副本创建失败，整个批次应回滚。

## 5. 延伸和圆角

`EXTEND` 需要明确边界和目标，`FILLET` 需要两条可连接曲线和有效半径。建议先做预览，再提交：

```text
选择两条曲线 → 输入 FILLET → 指定两侧拾取点 → 输入半径 → 查看结果
```

需要无副作用预览时使用 C++ 的 `Document::previewCurve()` 或画布预览路径，确认后再调用 `FILLET` 提交。

## 6. 工程出图示例

```python
import cad

doc = cad.context.active_document
with doc.transaction("带标注的安装板"):
    doc.layers.ensure("轮廓")
    doc.layers.ensure("文字")
    doc.layers.ensure("标注")
    cad.draw.rectangle((0, 0), (120, 80), layer="轮廓")
    cad.draw.text((10, 95), "MOUNTING PLATE", height=5, layer="文字")
    cad.draw.dim_linear((0, 0), (120, 0), (60, -10), layer="标注")
```

## 7. 质量检查

- 标注和文字使用独立图层，避免和轮廓混在一起。
- 标注基点使用几何坐标，不使用屏幕像素。
- 块定义名称要有稳定命名策略，避免重复覆盖。
- 镜像、阵列和圆角必须支持一次撤销。
- 重开工程后核对文字内容、字高、标注值和块插入数量。

测试入口：`coding/app/tests/examples_test.cpp`、`coding/commands/tests/session_test.cpp` 和 `python/examples/dimensioned_plate.py`。
