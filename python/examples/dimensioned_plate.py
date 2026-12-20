"""在新图中运行。单位沿用当前图纸，插入点为安装板左下角。"""
from math import isfinite, sqrt

import cad


def draw_plate(x=0, y=0, w=120, h=60):
    if not all(map(isfinite, (x, y, w, h))) or w < 110 or h < 55:
        raise ValueError("示例板需要 W ≥ 110、H ≥ 55，以便容纳孔和文字")
    doc = cad.context.active_document
    if doc is None:
        raise RuntimeError("请先新建图纸")

    def at(dx, dy):
        return x + dx, y + dy

    with doc.transaction("带尺寸的安装板"):
        for layer in ("外框", "安装孔", "尺寸", "说明"):
            doc.layers.ensure(layer)
        cad.draw.rectangle(at(0, 0), at(w, h), layer="外框")

        # 创建块时保留左下角的源圆。选用未占用的块名，避免误用其他图纸的同名块。
        name = "安装孔_D12"
        suffix = 1
        used = {block.name.casefold() for block in doc.blocks}
        while name.casefold() in used:
            suffix += 1
            name = f"安装孔_D12_{suffix}"
        center = at(15, 15)
        hole = cad.draw.circle(center, 6, layer="安装孔")
        doc.blocks.define(name, center, [hole])
        for position in (at(w - 15, 15), at(w - 15, h - 15), at(15, h - 15)):
            doc.blocks.insert(name, position, layer="安装孔")

        cad.draw.dim_linear(at(0, 0), at(w, 0), at(w / 2, -12), layer="尺寸")
        cad.draw.dim_linear(at(w, 0), at(w, h), at(w + 14, h / 2), angle=90, layer="尺寸")
        d = hole.radius / sqrt(2)
        cad.draw.dim_diameter(center, at(15 + d, 15 + d), leader=12, layer="尺寸")
        cad.draw.text(at(w / 2 - 22, h / 2 - 1.75), f"安装板  W{w:g} × H{h:g}", height=3.5, layer="说明")
    cad.ops.execute("ZOOM_EXTENTS")


if __name__ == "__main__":
    draw_plate()
