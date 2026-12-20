"""按图纸单位绘制 160 × 90 四孔板。"""
import cad


@cad.command("PLATE")
def plate():
    doc = cad.context.active_document
    with doc.transaction("四孔板"):
        for layer in ("OUTLINE", "HOLES", "CENTER"):
            doc.layers.ensure(layer)
        corners = [(0, 0), (160, 0), (160, 90), (0, 90), (0, 0)]
        for a, b in zip(corners, corners[1:]):
            cad.draw.line(a, b, layer="OUTLINE")
        for x in (15, 145):
            for y in (15, 75):
                cad.draw.circle((x, y), 5, layer="HOLES")
                cad.draw.line((x - 8, y), (x + 8, y), layer="CENTER")
                cad.draw.line((x, y - 8), (x, y + 8), layer="CENTER")
    cad.ops.execute("ZOOM_EXTENTS")
    print("已绘制四孔板，12 条直线，4 个圆")
