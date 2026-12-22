# 10　从二维轮廓到三维实体

## 1. 文档范围

本文说明三维实体、空间视图、拖动编辑、检查和 STEP。二维轮廓和工程图表达见 `04/07`。

## 2. 当前三维能力

| 能力 | 说明 |
| --- | --- |
| 基本实体 | 长方体、圆柱、球体 |
| 轮廓建模 | 使用二维闭合轮廓拉伸 |
| 布尔运算 | 并集、差集、交集 |
| 编辑 | 移动、复制、缩放、绕轴旋转、拖动和属性编辑 |
| 检查 | 表面积、体积、质心、拓扑、实体间距和干涉 |
| 交换 | `.agcad` 保存工程，STEP 导入和导出三维实体 |

## 3. 三维视图操作

三维旋转直接在画布内部完成：

- 按住右键拖动，环绕当前取景中心。
- 有选集时优先绕选集中心旋转。
- 点选查询后可以绕命中点旋转。
- 中键平移，滚轮缩放。
- `F3` 全图，`Shift+F3` 聚焦选集。
- 视图菜单提供顶、底、前、后、左、右和等轴测方向。

相机状态属于视口，不写入图纸和撤销历史。环绕期间使用轻量预览，松开后重建精确轮廓和拾取缓存。

## 4. 命令和 Python

```text
命令栏
└─ BOX / CYLINDER / SPHERE / EXTRUDE
   └─ Session::apply
      └─ OCCT Document

Python
└─ cad.draw.box / cylinder / sphere / extrude
   └─ _cad_native
      └─ Document::atomic
```

Python 示例：

```python
import cad

doc = cad.context.active_document
with doc.transaction("三维安装板"):
    plate = cad.draw.box((0, 0, 0), 120, 80, 10)
    for x in (20, 100):
        for y in (20, 60):
            tool = cad.draw.cylinder((x, y, -1), 6, 12)
            cad.ops.execute("SUBTRACT", target=plate, tool=tool)

cad.ops.execute("VISO")
```

球体：

```python
sphere = cad.draw.sphere((50, 30, 20), 15, layer="零件")
```

实体代理可以读取 `bounds3d`、类型和句柄。空间对象的移动和删除仍受文档、图层和事务校验。

## 5. 检查实体

```python
import cad

selected = list(cad.context.selection)
if len(selected) == 1:
    print(selected[0].inspect_solid())
elif len(selected) == 2:
    first, second = selected
    print(first.clearance_to(second))
    print(first.interferes(second))
```

界面中的“三维 → 点选查询”可以查询面面积、法向、边长、圆边半径和顶点坐标。子形状编号只在当前模型快照中有效，不能写入长期脚本。

## 6. 拖动和属性编辑

```text
鼠标按下实体
└─ move_gesture / solid_editor
   ├─ 固定当前目标和文档版本
   ├─ 根据屏幕位移生成预览
   ├─ 松开后创建 MoveEntity / ScaleSolid
   └─ Document::atomic 一次提交
```

如果图纸在拖动期间被其他操作修改，提交前应重新验证目标版本。按 `Esc` 取消，不增加撤销记录。

## 7. 保存和 STEP

- `.agcad` 保留二维图元、三维实体、图层、块、文字、视图和工程状态。
- STEP 只保存封闭三维实体，不包含二维标注、图层和撤销历史。
- 导出后会回读校验文件和总体积，导出不改变当前保存点。

## 8. 当前边界

当前分支仍缺少三维边圆角和倒角、工作平面、三维捕捉、参数化特征历史、装配约束、三维工程图联动和原生 DWG/DXF 交换。建设顺序见 `12`。

## 9. 相关代码

```text
coding/occt/solids.cpp       实体创建和布尔
coding/occt/editing.cpp      编辑批次
coding/occt/inspection.cpp   物性、间距和干涉
coding/occt/viewport.cpp     视图、投影和拾取
coding/app/drawing/          导航、拖动和实体编辑
python/examples/mounting_plate_3d.py  三维案例
```
