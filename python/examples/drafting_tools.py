"""在当前文档创建一块带长圆孔的安装板。整次脚本可以一次撤销。"""
import cad

doc = cad.context.active_document
execute = cad.ops.execute

with doc.transaction("长圆孔安装板"):
    for name in ("板轮廓", "安装孔", "中心线"):
        doc.layers.ensure(name)

    outline = cad.draw.rectangle((0, 0), (160, 90), layer="板轮廓")
    execute("OFFSET", entities=[outline], distance=4, side=(80, 10))

    # 复制出左侧双孔，再将副本绕两排孔之间的基点旋转到右侧。
    hole = cad.draw.circle((16, 16), 5, layer="安装孔")
    top = execute("COPY", entities=[hole], delta=(0, 58)).entity
    right = execute("COPY", entities=[hole, top], delta=(64, 0))
    execute("ROTATE", entities=right.entities, base=(112, 45), angle=180)

    # 长圆孔由两条直边和两段三点圆弧组成。
    lower = cad.draw.line((53, 33), cad.snap.orthogonal((53, 33), (107, 34)), layer="安装孔")
    execute("COPY", entities=[lower], delta=(0, 24))
    left_cap = cad.draw.arc((53, 57), (41, 45), (53, 33), layer="安装孔")
    right_cap = cad.draw.arc((107, 33), (119, 45), (107, 57), layer="安装孔")

    # 只剪掉两个弧交点之间的中心线，留下两端。
    axis = cad.draw.line((30, 45), (130, 45), layer="中心线")
    execute("TRIM", target=axis, cutters=[left_cap, right_cap], pick=(80, 45))
    # 弧心来自前面创建的真实图元。捕捉查询会看到同一事务内的修改。
    for cap in (left_cap, right_cap):
        x, _ = cad.snap.nearest(cap.center, tolerance=0.01).point
        cad.draw.polyline([(x - 4, 45), (x, 45), (x + 4, 45)], layer="中心线")
        cad.draw.line((x, 41), (x, 49), layer="中心线")

execute("ZOOM_EXTENTS")
