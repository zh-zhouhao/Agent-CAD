"""CENTERMARKS 和 HOLETABLE 共用选集筛选，绝不自动处理未选中的圆。"""
from math import isclose

import cad
from cad import hole_table as tables


DIAMETER = ("筛选孔径（0 取全部圆）", 0, False)


def selected_holes():
    diameter = cad.context.parameters["diameter"]
    if diameter < 0:
        raise ValueError("筛选孔径不能为负")
    selected = cad.context.selection
    holes = [e for e in selected if e.type == "CIRCLE" and e.planar
             and (diameter == 0 or isclose(2 * e.radius, diameter, rel_tol=0, abs_tol=1e-7))]
    if not holes:
        print("请先选择符合孔径的二维圆，块内圆不会自动展开")
    else:
        print(f"匹配圆 {len(holes)} 个，跳过 {len(selected) - len(holes)} 个")
    return holes


def output_layer(doc, name):
    layer = doc.layers.ensure(name)
    if layer.locked or not layer.visible:
        raise ValueError(f"请先显示并解锁图层 {name}")
    return layer.name


@cad.command("CENTERMARKS", parameters={"diameter": DIAMETER, "extra": ("越过圆边长度", 2, True)})
def center_marks():
    holes = selected_holes()
    if not holes:
        return
    if len(holes) > 250:
        raise ValueError("一次最多处理 250 个圆，请缩小选择范围")
    # 同心圆只按最大半径画一组十字。只查自己的目标层，端点顺序不影响匹配。
    extra = cad.context.parameters["extra"]
    reach = {}
    for hole in holes:
        reach[hole.center] = max(reach.get(hole.center, 0), hole.radius + extra)
    doc = cad.context.active_document
    with doc.transaction("批量添加圆心十字"):
        layer = output_layer(doc, "孔中心线")
        existing = {tuple(sorted((e.start, e.end))) for e in doc.model_space
                    if e.layer == layer and e.type == "LINE" and e.planar}
        added = 0
        for (x, y), d in reach.items():
            for a, b in [((x - d, y), (x + d, y)), ((x, y - d), (x, y + d))]:
                if (a, b) not in existing:
                    cad.draw.line(a, b, layer=layer)
                    added += 1
    print(f"处理 {len(reach)} 处圆心，新增 {added} 条中心线")


@cad.command("HOLETABLE", parameters={
    "diameter": DIAMETER,
    "x": ("表格左上角 X", 110, False),
    "y": ("表格左上角 Y", 80, False),
    "height": ("字高", 3.5, True),
})
def hole_table():
    holes = selected_holes()
    if not holes:
        return
    p = cad.context.parameters
    rows = tables.make_rows((e.id, *e.center, 2 * e.radius) for e in holes)
    with cad.context.active_document.transaction("生成静态孔位表"):
        tables.draw(rows, p["x"], p["y"], p["height"])
    cad.ops.execute("ZOOM_EXTENTS")
    print(f"已生成 {len(holes)} 行孔位表，绝对坐标取三位小数，源圆变化后需重新生成")
