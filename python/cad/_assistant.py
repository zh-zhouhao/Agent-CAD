"""助手本地工具。模型可建议操作和绘圆参数，图纸校验、方案、执行与复核留在宿主。"""
from collections import Counter
from itertools import combinations
import json
from math import cos, dist, isfinite, radians, sin, tau

import cad
from . import hole_table


def _json(value):
    return json.dumps(value, ensure_ascii=False, sort_keys=True, allow_nan=False, separators=(",", ":"))


def _number(rule, key, minimum=None):
    value = rule[key]
    if type(value) not in (float, int) or not isfinite(value) or (minimum is not None and value < minimum):
        raise ValueError(f"规则参数无效 {key}")
    return value


def _inspect(doc):
    # 只把固定类别的数量交给模型。图层名、文本、句柄、坐标、文件路径均留在本地。
    types = {"CIRCLE", "LINE", "POLYLINE", "ARC", "INSERT", "TEXT", "DIMENSION"}
    counts = Counter(kind if kind in types else "OTHER" for kind in (e.type for e in doc.model_space))
    summary = dict(entities=counts.total(), layers=len(tuple(doc.layers)), selected=len(cad.context.selection),
                   types=dict(counts))
    return dict(summary=summary, detail=f"模型空间 {counts.total()} 个对象，{summary['layers']} 层，"
                f"已选择 {summary['selected']} 个。\n" + " · ".join(f"{k} {v}" for k, v in sorted(counts.items())))


def _holes(doc, rule):
    if rule["scope"] == "selection":
        source = cad.context.selection
    elif rule["scope"] == "layer" and rule["layer"].strip():
        name = rule["layer"].strip().casefold()
        source = [e for e in doc.model_space if e.layer.casefold() == name]
    else:
        raise ValueError("请选择目标图层或手选圆")
    circles = [e for e in source if e.type == "CIRCLE"]
    if not 1 <= len(circles) <= 64:
        raise ValueError("范围内应有 1 至 64 个直接圆。请核对图层或先选择圆，块内圆不展开")
    if any(not e.planar for e in circles):
        raise ValueError("范围内有非二维圆，请缩小检查范围")
    return circles


def _targets(rule):
    if not rule["layout"]:
        return []
    n = _number(rule, "count", 3)
    if n > 64 or n != int(n):
        raise ValueError("均布孔数应为 3 至 64 的整数")
    r = _number(rule, "pitch", 1e-6) / 2
    x, y = _number(rule, "cx"), _number(rule, "cy")
    angle = radians(_number(rule, "angle") % 360)
    return [(x + r * cos(angle + i * tau / n), y + r * sin(angle + i * tau / n)) for i in range(int(n))]


def _check(doc, rule):
    holes = _holes(doc, rule)
    diameter = _number(rule, "diameter", 1e-6)
    tol = _number(rule, "tolerance", 0)
    gap = _number(rule, "gap", 0)
    targets = _targets(rule)
    blocked = []
    if targets and len(targets) != len(holes):
        blocked.append(f"要求 {len(targets)} 孔，实际 {len(holes)} 孔，不能自动增删孔")
    used = set()
    rows = []
    size_errors = position_errors = 0
    for hole in holes:
        layer = doc.layers.get(hole.layer)
        x, y = hole.center
        d = 2 * hole.radius
        new_d = d
        new_point = (x, y)
        if abs(d - diameter) > tol + 1e-9:
            size_errors += 1
            new_d = diameter
        if targets:
            # 只校正每个标准孔位附近的唯一候选。远离阵列、争用目标或缺孔时不猜测。
            distance, index = min((dist(hole.center, point), i) for i, point in enumerate(targets))
            if distance > tol + 1e-9:
                position_errors += 1
                new_point = targets[index]
            if distance >= dist(targets[0], targets[1]) * 0.25 or index in used:
                blocked.append(f"#{hole.id:X} 偏差过大或目标重复，需人工匹配")
            used.add(index)
        if layer.locked or not layer.visible:
            blocked.append(f"#{hole.id:X} 所在图层已锁定或不可见")
        rows.append([str(hole.id), [x, y, d], [*new_point, new_d]])

    def clearance(a, b):
        return dist(a[:2], b[:2]) - (a[2] + b[2]) / 2

    current_gaps = bad_gaps = 0
    for a, b in combinations(rows, 2):
        if clearance(a[1], b[1]) < gap - 1e-9:
            current_gaps += 1
        if clearance(a[2], b[2]) < gap - 1e-9:
            bad_gaps += 1
            if bad_gaps <= 5:
                blocked.append(f"#{int(a[0]):X} 与 #{int(b[0]):X} 修正后净距仍不足 {gap:g}")
    changes = [row for row in rows if row[1] != row[2]]
    summary = dict(holes=len(rows), diameter_errors=size_errors, position_errors=position_errors,
                   clearance_errors=current_gaps, changes=len(changes), blocked=bool(blocked))
    notes = [f"检查 {len(rows)} 孔，孔径异常 {size_errors}，位置异常 {position_errors}，净距不足 {current_gaps} 对。"]
    notes.extend("禁止自动修改 · " + issue for issue in blocked)
    return rows, summary, notes


def _plan(doc, rule, intent):
    if intent not in ("check", "repair", "table", "repair_table"):
        raise ValueError("未开放的助手操作")
    rows, summary, notes = _check(doc, rule)
    repair = intent in ("repair", "repair_table")
    table = intent in ("table", "repair_table")
    changes = [r for r in rows if repair and r[1] != r[2]]
    # 检查值和拟写入值分开展示。仅制表始终引用实测孔，避免误以为表里已套用标准值。
    if summary["changes"]:
        notes.append(f"拟修正 {len(changes)} 个孔" if changes and not summary["blocked"] else "偏差明细（实测 → 目标，不修改孔）")
        for handle, old, new in rows:
            fields = []
            for label, before, after in zip(("X", "Y", "直径"), old, new):
                if before != after:
                    fields.append(f"{label} {before:.15g} → {after:.15g}")
            if fields:
                notes.append(f"#{int(handle):X}  " + "，".join(fields))
    if intent == "table":
        notes.append("仅制表，按实测数据填写，保留当前孔位和孔径。")
    if intent == "repair":
        notes.append("仅修正孔，已有孔位表不会同步更新。")
    updates = []
    if table and not summary["blocked"]:
        values = [(int(r[0]), *(r[2] if repair else r[1])) for r in rows]
        updates = hole_table.changes(doc, hole_table.make_rows(values))
        if updates is None:
            x, y, h = _number(rule, "tx"), _number(rule, "ty"), _number(rule, "height", 0.01)
            notes.append(f"新建 {len(rows)} 行孔位表，左上角 ({x:.15g}, {y:.15g})，字高 {h:.15g}")
        else:
            notes.append(f"原位更新孔位表 {len(updates)} 个单元格，保留边框和位置")
            for handle, old, new in updates:
                notes.append(f"单元格 #{int(handle):X}  {old} → {new}")
    can_apply = not summary["blocked"] and bool(changes or updates is None or updates)
    if not can_apply and not summary["blocked"] and intent != "check":
        notes.append("没有需要写入的变更。")
    # 把预览作为不可解释的字符串原样交还。避免句柄经 Qt 的 JSON double 丢失精度。
    stamp = _json([rule, intent, rows, updates]) if can_apply else ""
    return dict(summary=summary, detail="\n".join(notes), stamp=stamp), changes, updates, rows


def _circle(doc, action, data):
    # 只接收协议层归一化后的参数。校验与复核共用这份数据，不解析模型的描述文字。
    args = data.get("args")
    if not isinstance(args, dict) or set(args) != {"x", "y", "radius", "layer"}:
        raise ValueError("绘圆参数不完整或包含多余字段")
    x, y, radius, name = (args[key] for key in ("x", "y", "radius", "layer"))
    # 与宿主制图表单采用相同的数值范围，并避开几何内核的退化容差。
    if any(type(v) not in (int, float) or not isfinite(v) or abs(v) > 1e9 for v in (x, y, radius)):
        raise ValueError("绘圆坐标和半径必须是绝对值不超过 10 亿的有限数字")
    if radius <= 1e-9 or any(v + radius == v or v - radius == v for v in (x, y)):
        raise ValueError("半径太小，无法在该圆心位置可靠绘制")
    if (not isinstance(name, str) or not name or name != name.strip() or not name.isprintable()
            or len(name.encode("utf-16-le")) > 510 or any(c in name for c in '<>/\\":;?*|=,')):
        raise ValueError("图层名无效，请使用普通图层名称")
    layer = doc.layers.get(name)
    if layer is not None:
        name = layer.name
        if layer.locked or not layer.visible:
            raise ValueError(f"图层“{name}”已锁定、隐藏或冻结，请先核对图层状态")
    # 已有层和待建层是不同的写入范围。确认前重查，不能静默变更建层计划。
    stamp = _json(["draw_circle", args, name, layer is None])
    geometry = f"圆心 ({x:.15g}, {y:.15g})  ·  半径 {radius:.15g}  ·  直径 {2 * radius:.15g}"
    if action == "assistant_plan":
        verb = "新建" if layer is None else "使用已有"
        return dict(stamp=stamp, detail=f"{geometry}\n{verb}图层“{name}”，在模型空间新增 1 个圆。")
    if action != "assistant_apply" or data.get("stamp") != stamp:
        raise ValueError("绘圆方案已变化，请重新预览")

    with doc.transaction("AI 绘制圆"):
        doc.layers.ensure(name)
        circle = cad.draw.circle((x, y), radius, layer=name)
        actual = doc.entity(circle.id)
        if (actual.type != "CIRCLE" or not actual.planar or actual.layer != name
                or actual.center != (x, y) or actual.radius != radius):
            raise RuntimeError("绘圆复核失败，已撤销本次建层和绘圆")
        cad.ops.execute("ZOOM_EXTENTS")
    return dict(detail=f"已在图层“{name}”绘制并复核 1 个圆。\n{geometry}\n一次 UNDO 可撤销本次全部写入。")


def dispatch(action, data):
    doc = cad.context.active_document
    if action == "assistant_read":
        return _inspect(doc)
    if data.get("intent") == "draw_circle":
        return _circle(doc, action, data)
    rule, intent = data["rule"], data["intent"]
    report, changes, updates, rows = _plan(doc, rule, intent)
    if action == "assistant_plan":
        return report
    if action != "assistant_apply" or not report["stamp"] or data.get("stamp") != report["stamp"]:
        raise ValueError("方案已过期或没有可以执行的操作，请重新检查")

    with doc.transaction("确认孔位修正和孔位表"):
        for handle, before, after in changes:
            hole = doc.entity(int(handle))
            if before[:2] != after[:2]:
                hole.center = after[:2]
            if before[2] != after[2]:
                cad.ops.execute("RADIUS", entities=[hole], radius=after[2] / 2)
        # 必须从写入后的实时数据库再次读回。任何一项失败都回滚整个命令。
        actual, verified, _ = _check(doc, rule)
        if intent != "table" and (verified["changes"] or verified["blocked"]):
            raise RuntimeError("孔位复核失败")
        if intent in ("table", "repair_table"):
            cells = hole_table.make_rows((int(r[0]), *r[1]) for r in actual)
            if updates is None:
                hole_table.draw(cells, rule["tx"], rule["ty"], rule["height"])
                cad.ops.execute("ZOOM_EXTENTS")
            else:
                for handle, _, text in updates:
                    doc.entity(int(handle)).set_text(text)
            if hole_table.changes(doc, cells) != []:
                raise RuntimeError("孔位表复核失败")
    note = f"已修改 {len(changes)} 个孔"
    if intent in ("table", "repair_table"):
        note += f"，已复核 {len(rows)} 行孔位表"
    return dict(detail=note + "。一次 UNDO 可撤销本次全部写入。")
