"""办公室布置草图。以毫米绘制，配合 BLOCKCOUNT、BLOCKTAG 练习块统计和编号。"""
from math import sqrt

import cad


def draw_office():
    doc = cad.context.active_document
    wall, openings, furniture, labels = "墙体", "门窗", "家具", "房间名称"
    with doc.transaction("办公室平面布置"):
        for layer in (wall, openings, furniture, labels):
            target = doc.layers.ensure(layer)
            if target.locked or not target.visible:
                raise ValueError(f"请先显示并解锁图层 {layer}")

        # 门窗处直接留洞。内隔墙与外墙共用一条闭合轮廓。
        cad.draw.polyline([(700, 0), (0, 0), (0, 6600), (1200, 6600), (1200, 6400),
                           (200, 6400), (200, 200), (700, 200)], closed=True, layer=wall)
        cad.draw.polyline([(1700, 0), (6500, 0), (6500, 200), (6100, 200),
                           (6100, 6400), (7300, 6400), (7300, 6600), (4800, 6600),
                           (4800, 6400), (5900, 6400), (5900, 200), (1700, 200)],
                          closed=True, layer=wall)
        cad.draw.polyline([(7500, 0), (10800, 0), (10800, 6600), (9600, 6600),
                           (9600, 6400), (10600, 6400), (10600, 200), (7500, 200)],
                          closed=True, layer=wall)
        for x in (700, 6500):
            cad.draw.line((x, 200), (x, 1200), layer=openings)
            diagonal = 1000 / sqrt(2)
            cad.draw.arc((x + 1000, 200), (x + diagonal, 200 + diagonal), (x, 1200), layer=openings)
        for left, right in ((1200, 4800), (7300, 9600)):
            for y in (6440, 6560):
                cad.draw.line((left, y), (right, y), layer=openings)
            mid = (left + right) / 2
            cad.draw.line((mid, 6440), (mid, 6560), layer=openings)

        def define_symbol(base_name, boxes):
            # 只删除本命令创建的定义源。所有实际家具都用参照，便于准确计数。
            name = base_name
            index = 1
            while doc.blocks.get(name):
                index += 1
                name = f"{base_name}_{index}"
            sources = [cad.draw.rectangle(a, b, layer=furniture) for a, b in boxes]
            doc.blocks.define(name, (0, 0), sources)
            for source in sources:
                source.delete()
            return name

        desk = define_symbol("办公工位", [((-750, -350), (750, 350)), ((-240, -930), (240, -450)),
                                         ((-240, 90), (240, 210))])
        chair = define_symbol("会议椅", [((-240, -230), (240, 230)), ((-220, -190), (220, -120))])
        first = doc.blocks.insert(desk, (1850, 2900), layer=furniture)
        cad.ops.execute("ARRAY", entities=[first], columns=2, rows=2, dx=2400, dy=2200)
        cad.draw.rectangle((7650, 2250), (9050, 4950), layer=furniture)
        for y in (2700, 3600, 4500):
            doc.blocks.insert(chair, (7280, y), rotation=-90, layer=furniture)
            doc.blocks.insert(chair, (9420, y), rotation=90, layer=furniture)
        cad.draw.text((2100, 900), "01   开放办公区", 230, layer=labels)
        cad.draw.text((7820, 900), "02   会议室", 230, layer=labels)
    cad.ops.execute("ZOOM_EXTENTS")
    print(f"办公室 10800 × 6600，{desk} 4 套，{chair} 6 把")


if __name__ == "__main__":
    draw_office()
