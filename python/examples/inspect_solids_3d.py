"""选择一个或两个三维零件后运行，只在控制台输出检查结果。"""

import cad


def inspect_selection():
    parts = cad.context.selection
    if not 1 <= len(parts) <= 2 or any(part.type != "3DSOLID" for part in parts):
        raise ValueError("请在三维画布中选择一个或两个实体，按住 Shift 可以加选")

    for part in parts:
        report = part.inspect_solid()
        state = "有效" if report["valid"] else "异常"
        print(f"实体 {part.id:X} · {part.layer} · 拓扑{state}")
        print(f"  {report['solids']} 个封闭体，{report['faces']} 个面，"
              f"{report['edges']} 条边，{report['vertices']} 个顶点")
        print(f"  表面积 {report['area']:.6g} mm²，体积 {report['volume']:.6g} mm³")
        print("  均质体质心", tuple(round(value, 6) for value in report["centroid"]))

    if len(parts) == 2:
        first, second = parts
        gap = first.clearance_to(second)
        print(f"最小间距 {gap['distance']:.8g} mm")
        if gap["distance"] <= 1e-7:
            print("存在体积干涉" if first.interferes(second) else "未检测到体积干涉")
        else:
            print("最近点", gap["first"], gap["second"])


inspect_selection()
