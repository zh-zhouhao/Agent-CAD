"""将选中的圆统一改为直径 12 个图纸单位。非圆忽略，锁定层拒绝整批修改。"""
import cad

diameter = 12.0
holes = [item for item in cad.context.selection if item.type == "CIRCLE"]
if not holes:
    print("请先选中要改孔径的圆")
else:
    doc = cad.context.active_document
    with doc.transaction("统一孔径"):
        result = cad.ops.execute("RADIUS", entities=holes, radius=diameter / 2)
    print(f"选中 {len(holes)} 个圆，实际修改 {result.changed_count} 个")
