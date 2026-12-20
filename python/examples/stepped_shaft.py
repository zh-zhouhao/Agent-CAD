"""阶梯轴的主视图和左端视图。新图运行后可叠加 sheet_frame.py。"""
import cad


def draw_shaft(x=80, y=158):
    doc = cad.context.active_document
    # 从左至右记录每段的长度、半径。由同一组数据推导轮廓、投影和尺寸。
    sections = [(42, 12), (30, 18), (54, 26), (34, 16), (26, 10)]
    chamfer = 2
    stations = [x]
    for length, _ in sections:
        stations.append(stations[-1] + length)
    end = stations[-1]
    top = [(x, y + sections[0][1] - chamfer), (x + chamfer, y + sections[0][1])]
    for i in range(1, len(sections)):
        top.extend([(stations[i], y + sections[i - 1][1]), (stations[i], y + sections[i][1])])
    top.extend([(end - chamfer, y + sections[-1][1]), (end, y + sections[-1][1] - chamfer)])
    bottom = [(px, 2 * y - py) for px, py in reversed(top)]
    outer = max(radius for _, radius in sections)
    cx = end + outer + 42

    with doc.transaction("阶梯轴双视图"):
        for layer in ("轴轮廓", "轴线", "轴标注"):
            target = doc.layers.ensure(layer)
            if target.locked or not target.visible:
                raise ValueError(f"请先显示并解锁图层 {layer}")
        cad.draw.polyline(top + bottom, closed=True, layer="轴轮廓")
        # 轴肩的内侧投影边只跨过较细的轴段，避免与外轮廓重叠。
        for px, left, right in zip(stations[1:-1], sections, sections[1:]):
            radius = min(left[1], right[1])
            cad.draw.line((px, y - radius), (px, y + radius), layer="轴轮廓")
        for px, radius in [(x + chamfer, sections[0][1]), (end - chamfer, sections[-1][1])]:
            cad.draw.line((px, y - radius), (px, y + radius), layer="轴轮廓")
        cad.draw.line((x - 7, y), (end + 7, y), layer="轴线")

        # 从左端观察，已经被前面大轴肩遮住的台阶不画成可见圆。
        visible_radius = sections[0][1] - chamfer
        cad.draw.circle((cx, y), visible_radius, layer="轴轮廓")
        for _, radius in sections:
            if radius > visible_radius:
                cad.draw.circle((cx, y), radius, layer="轴轮廓")
                visible_radius = radius
        reach = outer + 6
        cad.draw.line((cx - reach, y), (cx + reach, y), layer="轴线")
        cad.draw.line((cx, y - reach), (cx, y + reach), layer="轴线")

        for i, (length, radius) in enumerate(sections):
            a, b = stations[i:i + 2]
            cad.draw.dim_linear((a, y + radius), (b, y + radius),
                                (a + length / 2, y + outer + 14), layer="轴标注")
            cad.draw.text((a + length / 2 - 5, y + 2.5), f"Ø{radius * 2}", 3.2, layer="轴标注")
        cad.draw.dim_linear((x, bottom[-1][1]), (end, bottom[0][1]),
                            ((x + end) / 2, y - outer - 16), layer="轴标注")
        cad.draw.text((x, y - outer - 30), f"两端倒角  {chamfer} × 45°", 3.5, layer="轴标注")
        cad.draw.text((cx - 10, y - outer - 15), "左端视图", 4, layer="轴标注")
    cad.ops.execute("ZOOM_EXTENTS")
    print(f"阶梯轴  总长 {end - x}，最大直径 {outer * 2}，共 {len(sections)} 段")


if __name__ == "__main__":
    draw_shaft()
