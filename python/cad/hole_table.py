"""HOLETABLE 和助手共用的孔位表。只从本图圆读取数据，不解释模型返回的文字。"""
from math import isclose
import re

import cad

LAYER = "孔位表"
HEADERS = ("句柄", "圆心 X", "圆心 Y", "直径")


def make_rows(values):
    """输入 (句柄, x, y, 直径)。按显示精度排序，消除阵列中的浮点尾差。"""
    ordered = [(round(x, 3), round(y, 3), d, handle) for handle, x, y, d in values]
    if not 1 <= len(ordered) <= 64:
        raise ValueError("孔位表需要 1 至 64 个二维圆")
    ordered.sort(key=lambda v: (-v[1], v[0], v[2], v[3]))
    return [HEADERS] + [(f"#{handle:X}", f"{x:z.3f}", f"{y:z.3f}", f"{d:.3f}")
                        for x, y, d, handle in ordered]


def _title(rows):
    """内部辅助函数 _title，负责完成本模块的校验或数据转换。"""
    return f"孔位表    /    {len(rows) - 1} 孔"


def draw(rows, x, y, height):
    """把结构化数据绘制到当前文档中。"""
    layer = cad.context.active_document.layers.ensure(LAYER)
    if layer.locked or not layer.visible:
        raise ValueError("请先显示并解锁孔位表图层")
    borders = [x]
    for column in zip(*rows):
        width = max(6, max(map(len, column)) + 2) * height
        borders.append(borders[-1] + width)
    step = 2.8 * height
    bottom = y - (len(rows) + 1) * step
    cad.draw.rectangle((x, bottom), (borders[-1], y), layer=layer.name)
    cad.draw.text((x + height, y - 1.95 * height), _title(rows), height, layer=layer.name)
    for boundary in borders[1:-1]:
        cad.draw.line((boundary, y - step), (boundary, bottom), layer=layer.name)
    for i, row in enumerate(rows, 1):
        top = y - step * i
        cad.draw.line((x, top), (borders[-1], top), layer=layer.name)
        for left, label in zip(borders, row):
            cad.draw.text((left + height, top - 1.95 * height), label, height, layer=layer.name)


def changes(doc, rows):
    """返回需要更新的单元格。没有旧表时返回 None。无法唯一识别旧表时拒绝覆盖。"""
    layer = doc.layers.get(LAYER)
    if not layer:
        return None
    if layer.locked or not layer.visible:
        raise ValueError("孔位表图层已锁定或不可见")
    items = [e for e in doc.model_space if e.layer == layer.name]
    if not items:
        return None

    def require(condition):
        """执行 require 操作，并返回调用方需要的结果。"""
        if not condition:
            raise ValueError("孔位表层须只有一张同一组孔的完整表，且列宽充足。请先人工核对旧表")

    # 只接受本模块生成的网格、表头和同一组句柄。保留边框、位置和文字句柄，绝不清空整层。
    texts = [e for e in items if e.type == "TEXT"]
    lines = [e for e in items if e.type == "LINE"]
    boxes = [e for e in items if e.type == "POLYLINE"]
    require(len(boxes) == 1 and len(lines) == len(rows) + 3 and len(texts) == 4 * len(rows) + 1
            and len(items) == len(lines) + len(texts) + 1 and all(e.planar for e in items))
    box = boxes[0]
    require(box.closed and len(box.points) == 4)
    (x, y0), _, (right, y), _ = box.points
    h = texts[0].height
    step = 2.8 * h

    def near(a, b):
        """执行 near 操作，并返回调用方需要的结果。"""
        return isclose(a, b, rel_tol=0, abs_tol=1e-7)

    def key(point):
        """执行 key 操作，并返回调用方需要的结果。"""
        return tuple(round(v, 6) for v in point)

    require(h > 0 and near(y - y0, (len(rows) + 1) * step)
            and box.points[1] == (right, y0) and box.points[3] == (x, y))
    borders = [x] + sorted(e.start[0] for e in lines if near(e.start[0], e.end[0])) + [right]
    require(len(borders) == 5)
    grid = {(key(e.start), key(e.end)) for e in lines}
    for bx in borders[1:-1]:
        require((key((bx, y - step)), key((bx, y0))) in grid)
    cells = {key(e.position): e for e in texts}
    require(len(cells) == len(texts) and all(near(e.height, h) and near(e.rotation, 0) for e in texts))
    title = cells.get(key((x + h, y - 1.95 * h)))
    require(title and title.text == _title(rows))
    updates = []
    handles = set()
    for i, row in enumerate(rows, 1):
        top = y - step * i
        require((key((x, top)), key((right, top))) in grid)
        for j, value in enumerate(row):
            cell = cells.get(key((borders[j] + h, top - 1.95 * h)))
            require(cell and (len(value) + 1) * h <= borders[j + 1] - borders[j] + 1e-7)
            if i == 1:
                require(cell.text == value)
            elif j == 0:
                handles.add(cell.text)
            else:
                require(re.fullmatch(r"-?[0-9]+[.][0-9]{3}", cell.text))
            if cell.text != value:
                updates.append([str(cell.id), cell.text, value])
    require(handles == {r[0] for r in rows[1:]})
    return updates
