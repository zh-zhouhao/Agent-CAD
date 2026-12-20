"""COLUMNGRID 在每个轴线交点放置矩形柱，用数字和字母标记轴线。"""
import cad


def axis_count(value):
    if not 2 <= value <= 12 or int(value) != value:
        raise ValueError("行、列均为轴线数，必须是 2 至 12 的整数")
    return int(value)


@cad.command("COLUMNGRID", parameters={
    "x": ("左下轴交点 X", 0, False),
    "y": ("左下轴交点 Y", 0, False),
    "columns": ("轴线列数", 5, True),
    "rows": ("轴线行数", 4, True),
    "dx": ("列间距 X", 6000, True),
    "dy": ("行间距 Y", 4500, True),
    "width": ("柱宽（W）", 600, True),
    "height": ("柱高（H）", 500, True),
})
def column_grid():
    p = cad.context.parameters
    x, y, dx, dy = p["x"], p["y"], p["dx"], p["dy"]
    columns, rows = axis_count(p["columns"]), axis_count(p["rows"])
    w, h = p["width"], p["height"]
    if w >= dx or h >= dy:
        raise ValueError("柱宽和柱高必须分别小于列间距和行间距")
    doc = cad.context.active_document
    xmax, ymax = x + dx * (columns - 1), y + dy * (rows - 1)
    # 按较短的跨度定字高和气泡大小，适配不同图形单位。
    radius = min(dx, dy) * 0.09
    left, bottom = x - w / 2 - 4 * radius, y - h / 2 - 4 * radius

    def bubble(cx, cy, label):
        cad.draw.circle((cx, cy), radius, layer="轴号")
        cad.draw.text((cx - 0.32 * radius * len(label), cy - 0.42 * radius),
                      label, height=0.84 * radius, layer="轴号")

    with doc.transaction("带轴号的矩形柱网"):
        for name in ("定位轴线", "轴号", "矩形柱"):
            layer = doc.layers.ensure(name)
            if layer.locked or not layer.visible:
                raise ValueError(f"请先显示并解锁图层 {name}")
        for i in range(columns):
            cx = x + i * dx
            cad.draw.line((cx, bottom + radius), (cx, ymax + h / 2 + radius), layer="定位轴线")
            bubble(cx, bottom, str(i + 1))
        for i in range(rows):
            cy = y + i * dy
            cad.draw.line((left + radius, cy), (xmax + w / 2 + radius, cy), layer="定位轴线")
            bubble(left, cy, "ABCDEFGHJKLM"[i])
        # 阵列的行列数包含原件，按柱中心定位，首柱左下点需要减半个柱宽和柱高。
        first = cad.draw.rectangle((x - w / 2, y - h / 2), (x + w / 2, y + h / 2), layer="矩形柱")
        cad.ops.execute("ARRAY", entities=[first], columns=columns, rows=rows, dx=dx, dy=dy)
    cad.ops.execute("ZOOM_EXTENTS")
    print(f"{columns} 列 × {rows} 行，共 {columns * rows} 根柱，轴网跨度 {xmax - x:g} × {ymax - y:g}")
