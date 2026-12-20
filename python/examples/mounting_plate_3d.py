"""在当前图中生成一块四孔安装板。Ctrl+Z 可撤销整次运行。"""
from math import isclose, pi

import cad


def mounting_plate(length=120, width=80, thickness=10, margin=12, radius=4):
    if not (0 < radius < margin and 2 * (margin + radius) < min(length, width) and thickness > 0):
        raise ValueError("请检查板厚、孔径、孔间距和边距")

    doc = cad.context.active_document
    layer = "三维安装板"
    with doc.transaction("拉伸安装板并加工四个通孔"):
        doc.layers.ensure(layer)
        profile = cad.draw.rectangle((0, 0), (length, width), layer=layer)
        plate = cad.draw.extrude(profile, thickness, layer=layer)
        profile.delete()  # 只移除脚本自己创建的构造轮廓。
        for x in (margin, length - margin):
            for y in (margin, width - margin):
                # 让刀具体上下各伸出 1 个图形单位，避免端面重合。
                drill = cad.draw.cylinder((x, y, -1), radius, thickness + 2, layer=layer)
                cad.ops.execute("SUBTRACT", target=plate, tool=drill)
        expected = thickness * (length * width - 4 * pi * radius**2)
        if plate.volume is not None and not isclose(plate.volume, expected, rel_tol=1e-6):
            raise RuntimeError("孔加工后体积校验失败")
        print(f"四孔安装板  {length} × {width} × {thickness}    4 × Ø{2 * radius}    理论体积 {expected:.3f}")
    cad.ops.execute("VISO")
    return plate


if __name__ == "__main__":
    mounting_plate()
