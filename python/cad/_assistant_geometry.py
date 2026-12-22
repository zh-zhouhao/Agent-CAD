"""本机几何工具。只处理已声明的参数，模型不能指定句柄、表达式或命令名。"""
from collections import Counter
import json
from math import dist, isfinite, pi

import cad


ACTIONS = {"describe", "resize_circle", "set_center", "move", "copy", "set_layer",
           "draw_circle", "draw_sphere", "draw_line", "draw_rectangle", "create_layer"}
_NAMES = {"CIRCLE": "圆", "LINE": "直线", "POLYLINE": "多段线", "ARC": "圆弧", "INSERT": "块参照",
          "TEXT": "文字", "DIMENSION": "标注"}


class ToolInputError(ValueError):
    """只携带可返回网关的参数或消歧提示，禁止包含句柄、坐标及图纸原文。"""


def _number(value):
    """校验助手传入的有限数值，并限制其绝对值范围。"""
    if type(value) not in (int, float) or not isfinite(value) or abs(value) > 1e9:
        raise ToolInputError("请输入绝对值不超过 10 亿的有限数字。")
    return float(value)


def _radius(center, value):
    """校验半径，并拒绝在当前坐标下无法可靠表示的极小圆。"""
    radius = _number(value)
    if radius <= 1e-9 or any(v + radius == v or v - radius == v for v in center):
        raise ToolInputError("半径必须大于零，且在该圆心位置可精确表示。")
    return radius


def _layer(doc, name):
    """校验目标图层状态，并返回图层名和是否需要新建的标记。"""
    if (not isinstance(name, str) or not name or name != name.strip() or not name.isprintable()
            or len(name.encode("utf-16-le")) > 510 or any(c in name for c in '<>/\\":;?*|=,')):
        raise ToolInputError("图层名无效，请使用普通图层名称。")
    layer = doc.layers.get(name)
    if layer is not None:
        if layer.locked or not layer.visible:
            raise ToolInputError("目标图层已锁定、隐藏或冻结，请先核对图层状态。")
        return layer.name, False
    return name, True


def _point(x, y):
    """校验二维坐标并转换为浮点数。"""
    return _number(x), _number(y)


def _point3(x, y, z):
    """校验三维坐标并转换为浮点数。"""
    return _number(x), _number(y), _number(z)


def _xy(point):
    """把二维坐标格式化为助手面板使用的短文本。"""
    return f"({point[0]:.15g}, {point[1]:.15g})"


def _label(entity, *, identity=True):
    """把实体类型、句柄和图层组合成用户可读的标签。"""
    tag = f" #{entity.id:X}" if identity else ""
    return f"{_NAMES.get(entity.type, entity.type)}{tag}  ·  图层“{entity.layer}”"


def _resolve(doc, focus, target):
    """按当前选集、焦点或唯一对象解析助手操作目标。"""
    # 优先使用明确选择。焦点由宿主绑定到当前图及版本，严禁从模型或对话文本解析实体句柄。
    if target not in ("auto", "circle", "selected"):
        raise ToolInputError("请在画布上选择目标对象。")
    selected = cad.context.selection
    if selected:
        if len(selected) != 1:
            raise ToolInputError(f"已选 {len(selected)} 个对象，请只选一个目标后重试。")
        obj = selected[0]
    elif target == "selected":
        raise ToolInputError("当前没有选择对象，请先在画布上点选。")
    elif focus:
        obj = doc.entity(int(focus))
    else:
        candidates = [e for e in doc.model_space if target != "circle" or e.type == "CIRCLE"]
        if len(candidates) != 1:
            kind = "圆" if target == "circle" else "对象"
            raise ToolInputError(f"图中有 {len(candidates)} 个{kind}，请先点选一个目标{kind}，再重试。")
        obj = candidates[0]
    if target == "circle" and obj.type != "CIRCLE":
        raise ToolInputError("当前对象不是圆，请在画布上选中要操作的圆。")
    return obj


def _path_length(obj):
    """计算直线段多段线的开放长度或闭合周长。"""
    pts = obj.points
    length = sum(dist(a, b) for a, b in zip(pts, pts[1:]))
    return length + (dist(pts[-1], pts[0]) if obj.closed else 0)


def _describe_one(e):
    """生成单个实体的本地详情文本，不直接暴露给模型。"""
    head = _label(e, identity=False)
    if not e.planar:
        return head + "  ·  非平面对象"
    if e.type == "CIRCLE":
        r = e.radius
        return (f"{head}\n圆心 {_xy(e.center)}  ·  半径 {r:.15g}  ·  直径 {2*r:.15g}\n"
                f"周长 {2*pi*r:.10g}  ·  面积 {pi*r*r:.10g}")
    if e.type == "LINE":
        return f"{head}\n起点 {_xy(e.start)}  ·  终点 {_xy(e.end)}  ·  长度 {dist(e.start, e.end):.10g}"
    if e.type == "ARC":
        return f"{head}\n圆心 {_xy(e.center)}  ·  半径 {e.radius:.15g}  ·  圆心角 {e.sweep_angle:.10g}°"
    if e.type == "POLYLINE":
        pts = e.points
        length = _path_length(e)
        return f"{head}\n{len(pts)} 个顶点  ·  {'闭合' if e.closed else '开放'}  ·  长度 {length:.10g}"
    if e.type == "DIMENSION":
        return f"{head}\n测量值 {e.measurement:.10g}"
    return head


def _measure(obj, field):
    """仅显式的数值结果可进入普通测量通道。展示文案、图层与坐标单独处理。"""
    if not field:
        return dict(detail=_describe_one(obj))
    if field == "图层":
        return dict(detail=f"所在图层为“{obj.layer}”。")
    if not obj.planar:
        raise ToolInputError("请改用三维实体检查或选择二维平面对象。")
    value = None
    if obj.type == "CIRCLE":
        r = obj.radius
        if field == "圆心":
            return dict(detail=f"圆心 {_xy(obj.center)}。")
        value = {"半径": r, "直径": 2*r, "周长": 2*pi*r, "面积": pi*r*r}.get(field)
    elif obj.type == "LINE" and field == "长度":
        value = dist(obj.start, obj.end)
    elif obj.type == "POLYLINE" and field in ("长度", "周长", "面积"):
        if field != "长度" and not obj.closed:
            raise ToolInputError("多段线未闭合，无法确定面积或周长。")
        if field == "面积":
            # 以首个顶点为原点，避免大坐标下的抵消误差。
            pts = obj.points
            x, y = pts[0]
            area = sum((a[0]-x)*(b[1]-y) - (b[0]-x)*(a[1]-y) for a, b in zip(pts, pts[1:]))
            value = abs(area) / 2
        else:
            value = _path_length(obj)
    if value is None:
        raise ToolInputError("该对象不支持指定的测量项，请更换目标或查询属性。")
    label = "闭合轮廓的代数面积绝对值为" if field == "面积" and obj.type == "POLYLINE" else field
    return dict(detail=f"{label} {value:.10g}。", measurement={field: value})


def _describe(doc, topic, focus, field):
    """按查询主题读取图纸、图层、选集或单个对象的摘要。"""
    if topic == "drawing":
        counts = Counter(_NAMES.get(e.type, e.type) for e in doc.model_space)
        detail = f"模型空间 {counts.total()} 个对象，{len(tuple(doc.layers))} 层，已选 {len(cad.context.selection)} 个。"
        if field == "圆数":
            return dict(detail=f"模型空间有 {counts['圆']} 个圆。")
        return dict(detail=detail + "\n" + "  ·  ".join(f"{k} {v}" for k, v in counts.items()))
    if topic == "layers":
        counts = Counter(e.layer for e in doc.model_space)
        layers = tuple(doc.layers)
        rows = [f"共 {len(layers)} 个图层"]
        for layer in layers[:40]:
            state = "冻结" if layer.frozen else "可见" if layer.visible else "隐藏"
            rows.append(f"{layer.name}  ·  {counts[layer.name]} 个对象  ·  {state}" + ("  ·  锁定" if layer.locked else ""))
        if len(layers) > 40:
            rows.append("仅显示前 40 层。")
        return dict(detail="\n".join(rows))
    if topic == "selection":
        items = cad.context.selection
        if len(items) != 1:
            head = f"已选择 {len(items)} 个对象。" + ("仅显示前 12 个。" if len(items) > 12 else "")
            return dict(detail="\n".join([head, *(_describe_one(e) for e in items[:12])]))
        obj = items[0]
    elif topic in ("object", "circle"):
        obj = _resolve(doc, focus, "circle" if topic == "circle" else "auto")
    else:
        raise ToolInputError("请选择图纸、图层、选集或单个对象进行查询。")
    return dict(_measure(obj, field), focus=str(obj.id))


def _shape(e):
    """提取助手支持编辑的二维实体几何快照。"""
    if not e.planar:
        raise ToolInputError("请选择二维平面对象。")
    if e.type == "CIRCLE":
        return dict(center=e.center, radius=e.radius)
    if e.type == "LINE":
        return dict(points=(e.start, e.end), closed=False)
    if e.type == "POLYLINE":
        return dict(points=e.points, closed=e.closed)
    raise ToolInputError("当前只支持编辑二维圆、直线和直线段多段线。")


def _shift(shape, dx, dy):
    """按二维位移生成几何快照副本，不修改原对象。"""
    if "center" in shape:
        x, y = shape["center"]
        return dict(center=_point(x+dx, y+dy), radius=shape["radius"])
    return dict(points=tuple(_point(x+dx, y+dy) for x, y in shape["points"]), closed=shape["closed"])


def _require(args, *fields):
    """要求参数集合与操作定义完全一致，拒绝隐藏字段和遗漏字段。"""
    if set(args) != set(fields):
        raise ToolInputError("操作参数不完整或包含多余字段，请补充目标和尺寸。")


def _draw(intent, args):
    """根据绘制意图计算几何预览、图层和用户可读的说明。"""
    layer = args.pop("layer", "0")
    if intent == "draw_circle":
        _require(args, "x", "y", "radius")
        center = _point(args["x"], args["y"])
        radius = _radius(center, args["radius"])
        return (dict(center=center, radius=radius), layer, "圆",
                f"圆心 {_xy(center)}  ·  半径 {radius:.15g}  ·  直径 {2*radius:.15g}")
    if intent == "draw_sphere":
        _require(args, "x", "y", "z", "radius")
        center = _point3(args["x"], args["y"], args["z"])
        radius = _radius(center, args["radius"])
        return (dict(kind="sphere", center=center, radius=radius), layer, "球体",
                f"球心 ({center[0]:.15g}, {center[1]:.15g}, {center[2]:.15g})  ·  半径 {radius:.15g}")
    _require(args, "x1", "y1", "x2", "y2")
    x, y, u, v = (_number(args[k]) for k in ("x1", "y1", "x2", "y2"))
    if intent == "draw_rectangle":
        w, h = abs(u-x), abs(v-y)
        if min(w, h) <= 1e-9:
            raise ToolInputError("矩形需要两个不同的对角点，长度和高度均需大于零。")
        return (dict(points=((x, y), (u, y), (u, v), (x, v)), closed=True), layer, "矩形",
                f"对角点 {_xy((x, y))} 和 {_xy((u, v))}\n长度 {w:.15g}  ·  高度 {h:.15g}")
    length = dist((x, y), (u, v))
    if length <= 1e-9:
        raise ToolInputError("直线的两端点不能重合。")
    return (dict(points=((x, y), (u, v)), closed=False), layer, "直线",
            f"起点 {_xy((x, y))}  ·  终点 {_xy((u, v))}  ·  长度 {length:.10g}")


def _edit(intent, args, obj, before):
    """根据编辑意图计算目标几何、图层和确认前说明。"""
    layer = obj.layer
    if intent == "resize_circle":
        if len(args) != 1 or not set(args) <= {"radius", "diameter", "factor", "delta"}:
            raise ToolInputError("请给定半径、直径、缩放倍数或半径增量中的一项。")
        key, value = next(iter(args.items()))
        number, old = _number(value), before["radius"]
        new = {"radius": number, "diameter": number/2, "factor": old*number, "delta": old+number}[key]
        radius = _radius(before["center"], new)
        return (dict(before, radius=radius), layer, f"半径 {old:.15g} → {radius:.15g}  ·  直径 {2*old:.15g} → {2*radius:.15g}\n"
                f"圆心 {_xy(before['center'])} 保持不变。")
    if intent == "set_center":
        _require(args, "x", "y")
        center = _point(args["x"], args["y"])
        _radius(center, before["radius"])
        return dict(before, center=center), layer, f"圆心 {_xy(before['center'])} → {_xy(center)}"
    if intent == "set_layer":
        _require(args, "layer")
        return before, args["layer"], "保留几何和位置。"
    _require(args, "dx", "dy")
    dx, dy = _number(args["dx"]), _number(args["dy"])
    if dist((0, 0), (dx, dy)) <= 1e-9:
        raise ToolInputError("请提供非零位移。")
    result = _shift(before, dx, dy)
    if result == before:
        raise ToolInputError("位移过小，无法在当前位置可靠表示。")
    if "center" in result:
        _radius(result["center"], result["radius"])
    verb = "移动" if intent == "move" else "复制 1 份，原对象保留"
    return result, layer, f"{verb}，位移 ΔX {dx:.15g}，ΔY {dy:.15g}。"


def _write(intent, obj, shape, name, args):
    """把已通过校验的几何方案提交到 Python SDK。"""
    if intent == "draw_circle":
        return cad.draw.circle(shape["center"], shape["radius"], layer=name)
    if intent == "draw_sphere":
        return cad.draw.sphere(shape["center"], shape["radius"], layer=name)
    if intent == "draw_line":
        return cad.draw.line(*shape["points"], layer=name)
    if intent == "draw_rectangle":
        return cad.draw.rectangle(shape["points"][0], shape["points"][2], layer=name)
    if intent == "resize_circle":
        cad.ops.execute("RADIUS", entities=[obj], radius=shape["radius"])
    elif intent == "set_center":
        obj.center = shape["center"]
    elif intent == "set_layer":
        obj.layer = name
    elif intent in ("copy", "move"):
        result = cad.ops.execute("COPY" if intent == "copy" else "MOVE", entities=[obj], delta=(args["dx"], args["dy"]))
        if intent == "copy":
            if result.changed_count != 1 or result.entity.id == obj.id:
                raise RuntimeError("复制结果不符合预期。")
            return result.entity
    else:
        raise ToolInputError("未开放的编辑动作。")
    return obj


def dispatch(doc, action, data):
    """执行助手的规划或确认动作，并返回预览快照或复核结果。"""
    intent = data["intent"]
    if intent not in ACTIONS or not isinstance(data.get("args"), dict):
        raise ToolInputError("无效的几何操作。")
    args = data["args"].copy()
    focus = data.get("focus")
    if intent == "describe":
        field = args.pop("field", "")
        _require(args, "topic")
        if action != "assistant_plan":
            raise ToolInputError("查询不允许执行写入。")
        return _describe(doc, args["topic"], focus, field)

    obj = before = after = None
    if intent.startswith("draw_"):
        after, name, kind, description = _draw(intent, args)
        name, create = _layer(doc, name)
        verb = "新建" if create else "使用已有"
        detail = f"{description}\n{verb}图层“{name}”，在模型空间新增 1 个{kind}。"
        note = f"已在图层“{name}”绘制并复核 1 个{kind}。"
    elif intent == "create_layer":
        _require(args, "layer")
        name, create = _layer(doc, args["layer"])
        if not create:
            if action == "assistant_plan":
                return dict(detail=f"图层“{name}”已经存在。")
            raise ToolInputError("图层已经存在，请重新预览。")
        detail, note = f"新建图层“{name}”，保留当前绘制图层。", f"已新建图层“{name}”。"
    else:
        target = "circle" if intent in ("resize_circle", "set_center") else args.pop("target", "auto")
        obj = _resolve(doc, focus, target)
        before = _shape(obj)
        if "points" in before and len(before["points"]) > 2048:
            raise ToolInputError("多段线过长，请使用原生命令。")
        if intent != "copy":
            _layer(doc, obj.layer)
        after, name, change = _edit(intent, args, obj, before)
        name, create = _layer(doc, name)
        if before == after and name == obj.layer:
            if action == "assistant_plan":
                return dict(detail="目标已是指定值，无需修改。", focus=str(obj.id))
            raise ToolInputError("目标已变化，请重新预览。")
        detail = f"{_label(obj)}\n{change}"
        if intent == "set_layer":
            detail += f"\n{'新建并移至' if create else '移至'}图层“{name}”。"
        note = {"resize_circle": "已修改半径", "set_center": "已修改圆心", "copy": "已复制",
                "move": "已移动", "set_layer": "已更换图层"}[intent] + "并复核。"

    # 写入前根据实时对象重算。句柄只在宿主和 Python 间传递，不能经 JSON 浮点数舍入。
    source = (str(obj.id), obj.type, obj.layer, before) if obj else None
    # Qt 的 JSON 往返会把 15.0 写作 15。几何数字统一为 double，避免直径换算后误判方案失效。
    canonical = {key: float(v) if type(v) in (int, float) else v for key, v in data["args"].items()}
    stamp = json.dumps([intent, canonical, source, after, name, create],
                       sort_keys=True, allow_nan=False, ensure_ascii=False, separators=(",", ":"))
    if action == "assistant_plan":
        # 缩小圆时定位范围应同时容纳原圆和预览圆，便于直接比较。
        preview = dict(after, original_radius=before["radius"]) if intent == "resize_circle" else after
        return dict(detail=detail, stamp=stamp, preview=preview)
    if action != "assistant_apply" or data.get("stamp") != stamp:
        raise ToolInputError("方案已变化，请重新预览。")

    with doc.transaction("助手确认二维编辑"):
        doc.layers.ensure(name)
        if doc.layers.get(name) is None:
            raise RuntimeError("图层复核失败。")
        if after is None:
            return dict(detail=note)
        result = _write(intent, obj, after, name, args)
        actual = doc.entity(result.id)
        expected = obj.type if obj else {"draw_circle": "CIRCLE", "draw_sphere": "3DSOLID",
                                         "draw_line": "LINE", "draw_rectangle": "POLYLINE"}[intent]
        if intent == "draw_sphere":
            expected_low = tuple(value - after["radius"] for value in after["center"])
            expected_high = tuple(value + after["radius"] for value in after["center"])
            actual_bounds = actual.bounds3d
            valid_shape = actual_bounds is not None and all(
                abs(actual_bounds[0][index] - expected_low[index]) <= 1e-8 and
                abs(actual_bounds[1][index] - expected_high[index]) <= 1e-8
                for index in range(3))
        else:
            valid_shape = _shape(actual) == after
        if actual.type != expected or actual.layer != name or not valid_shape:
            raise RuntimeError("绘圆复核失败" if intent == "draw_circle" else "编辑结果复核失败")
        if intent == "copy" and (_shape(obj) != before or obj.layer != name):
            raise RuntimeError("复制后原对象已变化。")
        if intent.startswith("draw_"):
            cad.ops.execute("ZOOM_EXTENTS")
    if intent == "resize_circle":
        note = f"已将半径改为 {actual.radius:.15g}，圆心和图层不变。"
    elif intent == "set_center":
        note = f"圆心已移至 {_xy(actual.center)}。"
    elif intent in ("move", "copy", "set_layer"):
        note += " " + _label(actual)
    return dict(detail=note, focus=str(result.id))
