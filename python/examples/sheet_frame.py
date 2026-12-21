"""给 stepped_shaft.py 加一张横向 A3 模型空间图框。标题内容可以直接改。"""
import cad


def draw_sheet(title="阶梯轴", number="PO-M-001", revision="A"):
    doc = cad.context.active_document
    frame, notes = "图框", "标题栏"
    # 两个矩形分别表示纸张边界和图框，不修改实际打印或布局设置。
    with doc.transaction("横向图框和标题栏"):
        for name in (frame, notes):
            target = doc.layers.ensure(name)
            if target.locked or not target.visible:
                raise ValueError(f"请先显示并解锁图层 {name}")
        cad.draw.rectangle((0, 0), (420, 297), layer=frame)
        cad.draw.rectangle((20, 10), (410, 287), layer=frame)
        for x in (110, 210, 310):
            for y, dy in ((10, -3), (287, 3)):
                cad.draw.line((x, y), (x, y + dy), layer=frame)
        for y in (99, 198):
            for x, dx in ((20, -3), (410, 3)):
                cad.draw.line((x, y), (x + dx, y), layer=frame)
        for x, label in zip((60, 160, 260, 360), "1234"):
            cad.draw.text((x, 290), label, 3, layer=frame)
            cad.draw.text((x, 3), label, 3, layer=frame)
        for y, label in zip((50, 147, 243), "CBA"):
            cad.draw.text((9, y), label, 3, layer=frame)
            cad.draw.text((414, y), label, 3, layer=frame)

        # 下边和右边复用图框，避免重复线。每格保留独立的 TEXT 便于双击编辑。
        cad.draw.polyline([(240, 10), (240, 50), (410, 50)], layer=notes)
        cad.draw.line((240, 25), (410, 25), layer=notes)
        cad.draw.line((310, 10), (310, 50), layer=notes)
        cad.draw.line((366, 10), (366, 25), layer=notes)
        for x, y, height, label in (
            (245, 34, 4.2, "Agent-CAD  /  MECH"), (316, 34, 6, title),
            (245, 15, 3.5, f"图号   {number}"), (315, 15, 3.5, "比例   1:1"),
            (370, 15, 3.5, f"A3    版本   {revision}"),
        ):
            cad.draw.text((x, y), label, height, layer=notes)
    cad.ops.execute("ZOOM_EXTENTS")
    print(f"横向图框 420 × 297，图号 {number}，标题 {title}")


if __name__ == "__main__":
    draw_sheet()
