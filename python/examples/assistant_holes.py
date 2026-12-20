"""助手验收图。新图使用 EX-FLANGE-08 检查，预期一处孔径错误、一处孔心偏移。"""
from math import cos, radians, sin

import cad
from cad import hole_table


def sample():
    doc = cad.context.active_document
    if doc.model_space:
        raise ValueError("案例包含故意设置的错误，请新建空白图再运行")
    with doc.transaction("孔位检查样图"):
        for name in ("法兰轮廓", "螺栓孔"):
            layer = doc.layers.ensure(name)
            if not layer.visible or layer.locked:
                raise ValueError(f"请先显示并解锁图层 {name}")
        cad.draw.circle((0, 0), 80, layer="法兰轮廓")
        cad.draw.circle((0, 0), 32, layer="法兰轮廓")
        holes = []
        for index in range(8):
            angle = radians(22.5 + index * 45)
            x, y = 60 * cos(angle), 60 * sin(angle)
            if index == 1:
                x += 1.5
                y -= 0.5
            holes.append(cad.draw.circle((x, y), 6 if index == 0 else 7, layer="螺栓孔"))
        # 故意先生成一张带错误数据的旧表，检查助手是否只更新变化的单元格。
        rows = hole_table.make_rows((e.id, *e.center, 2 * e.radius) for e in holes)
        hole_table.draw(rows, 110, 80, 3.5)
    cad.ops.execute("ZOOM_EXTENTS")
    print("打开 AI 助手，选择 EX-FLANGE-08。预期修正 2 个孔并原位更新孔位表。")


if __name__ == "__main__":
    sample()
