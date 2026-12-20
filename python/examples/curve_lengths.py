"""只读。按图层汇总选中曲线的几何长度。未选择对象时统计模型空间。"""
from collections import Counter, defaultdict
from itertools import pairwise
from math import dist, fsum, radians, tau

import cad


def length(entity):
    if not entity.planar:
        return None
    match entity.type:
        case "LINE":
            return dist(entity.start, entity.end)
        case "CIRCLE":
            return tau * entity.radius
        case "ARC":
            return abs(radians(entity.sweep_angle)) * entity.radius
        case "POLYLINE":
            # 仅对直段多段线求和。额外计入末点至首点的闭合边。
            points = entity.points
            if entity.closed:
                points += points[:1]
            return fsum(dist(a, b) for a, b in pairwise(points))
    return None


def report():
    selected = cad.context.selection
    items = selected or cad.context.active_document.model_space
    groups = defaultdict(list)
    skipped = Counter()
    for item in items:
        value = length(item)
        if value is None:
            skipped[item.type] += 1
        else:
            groups[item.layer].append(value)
    print("选择集" if selected else "模型空间", "· 几何长度（图形单位，含辅助线，块不展开）")
    for layer, values in sorted(groups.items()):
        print(f"{layer}  {len(values)} 个  {fsum(values):.3f}")
    total = fsum(fsum(values) for values in groups.values())
    print(f"合计 {len(items) - skipped.total()} 个，长度 {total:.3f}，跳过 {skipped.total()} 个")
    if skipped:
        print("跳过类型", dict(sorted(skipped.items())))


if __name__ == "__main__":
    report()
