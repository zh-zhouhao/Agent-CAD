"""BLOCKCOUNT 统计直接参照。BLOCKTAG 为选中的二维参照添加独立编号。"""
from collections import Counter

import cad


@cad.command("BLOCKCOUNT")
def block_count():
    selected = cad.context.selection
    items = selected or cad.context.active_document.model_space
    counts = Counter((e.block_name, e.layer) for e in items if e.type == "INSERT")
    print("选择集" if selected else "模型空间", "· 块名 / 图层 / 数量")
    for (name, layer), count in sorted(counts.items()):
        print(f"{name} / {layer} / {count}")
    print(f"直接参照 {counts.total()} 个，跳过 {len(items) - counts.total()} 个，不展开嵌套块")


@cad.command("BLOCKTAG", parameters={
    "start": ("起始编号", 1, True),
    "height": ("字高", 125, True),
    "dx": ("相对插入点偏移 X", -140, False),
    "dy": ("相对插入点偏移 Y", 470, False),
})
def block_tag():
    p = cad.context.parameters
    selected = cad.context.selection
    refs = [e for e in selected if e.type == "INSERT" and e.planar]
    if not refs:
        print("请先选择需要编号的二维块参照")
        return
    if not 1 <= p["start"] <= 9999 or int(p["start"]) != p["start"]:
        raise ValueError("起始编号必须是 1 至 9999 的整数")
    if len(refs) > 200 or p["start"] + len(refs) - 1 > 9999:
        raise ValueError("一次最多标注 200 个参照，末号不得超过 9999")

    doc = cad.context.active_document
    layer = "块编号"
    labels = set()
    positions = set()
    for item in doc.model_space:
        if item.type == "TEXT" and item.layer.casefold() == layer.casefold():
            labels.add(item.text)
            if item.planar:
                positions.add(item.position)
    # 空间顺序与框选方向无关。同一点的参照无法分辨编号，整批拒绝以免堆字。
    ordered = sorted(refs, key=lambda e: (-e.position[1], e.position[0], e.id))
    pending = []
    for number, ref in enumerate(ordered, int(p["start"])):
        label = f"B{number:02d}"
        x, y = ref.position
        position = (x + p["dx"], y + p["dy"])
        if label in labels:
            raise ValueError(f"已有编号 {label}，请调整起始编号")
        if position in positions:
            raise ValueError("编号位置重合，请检查参照或更改文字偏移")
        positions.add(position)
        pending.append((position, label))

    with doc.transaction("块参照编号"):
        target = doc.layers.ensure(layer)
        if target.locked or not target.visible:
            raise ValueError(f"请先显示并解锁图层 {layer}")
        for position, label in pending:
            cad.draw.text(position, label, p["height"], layer=layer)
    print(f"已编号 {len(pending)} 个块，{pending[0][1]} 至 {pending[-1][1]}，跳过 {len(selected) - len(refs)} 个")
