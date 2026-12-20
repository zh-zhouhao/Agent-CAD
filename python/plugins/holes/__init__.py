import cad


@cad.command("MOVE_HOLES")
def move_holes():
    selected = cad.context.selection
    circles = [entity for entity in selected if entity.type == "CIRCLE"]
    if not circles:
        print("请先选择圆")
        return
    doc = cad.context.active_document
    with doc.transaction("圆归层"):
        doc.layers.ensure("HOLES")
        result = cad.ops.execute("CHPROP", entities=circles, layer="HOLES")
    print(f"已修改 {result.changed_count} 个圆，跳过 {len(selected) - result.changed_count} 个对象")
