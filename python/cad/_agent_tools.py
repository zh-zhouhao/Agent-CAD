"""模型可用的 CAD 工具目录。名称、参数约束、权限和执行函数在这里一起注册。"""
from math import isfinite

import cad
from . import _assistant as host
from ._assistant_geometry import ToolInputError


_TOOLS = {}
_NUMBER = {"type": "number", "minimum": -1e9, "maximum": 1e9}
_LAYER = {"type": "string", "minLength": 1, "maxLength": 255}
_TARGET = {"type": "string", "enum": ["auto", "selected", "circle"],
           "description": "明确指定选集用 selected，圆用 circle。auto 优先选集，再看最近对象或唯一对象。"}
_XY = {"x": _NUMBER, "y": _NUMBER}
_ENDS = {k: _NUMBER for k in ("x1", "y1", "x2", "y2")}
_SIZE = {"radius": _NUMBER, "diameter": _NUMBER}


def _register(name, description, handler, properties=None, required=(), *, plan=False):
    if name in _TOOLS:
        raise ToolInputError(f"助手工具重复注册 {name}")
    schema = dict(type="object", properties=properties or {}, required=list(required), additionalProperties=False)
    _TOOLS[name] = (dict(name=name, description=description, parameters=schema, plan=plan), handler)


def catalog():
    return [definition for definition, _ in _TOOLS.values()]


def _validate(schema, args):
    # 与发给模型的 Schema 共用字段表。只支持下面明确实现的标量类型，拒绝嵌套参数和隐藏字段。
    fields = schema["properties"]
    if not isinstance(args, dict) or not args.keys() <= fields.keys():
        raise ToolInputError("包含未开放的工具参数，请按工具定义重试。")
    for key in schema["required"]:
        if key not in args:
            raise ToolInputError(f"缺少参数 {key}，请补充后重试。")
    for key, value in args.items():
        spec = fields[key]
        if spec["type"] == "number":
            valid = type(value) in (float, int) and isfinite(value) and spec["minimum"] <= value <= spec["maximum"]
        elif spec["type"] == "string":
            valid = (isinstance(value, str) and value.isprintable() and value.strip() == value
                     and spec.get("minLength", 1) <= len(value) <= spec.get("maxLength", 255)
                     and ("enum" not in spec or value in spec["enum"]))
        else:
            valid = False
        if not valid:
            raise ToolInputError(f"参数 {key} 的类型或范围无效。")


def _result(detail, data, *, focus="", proposal=None):
    # 输出按允许字段组装，绝不把整个领域报告（含句柄、图纸文字或 stamp）交给网关。
    return dict(output=dict(ok=True, data=data), detail=detail, focus=focus, proposal=proposal)


def _drawing(context, args):
    report = host._inspect(cad.context.active_document)
    return _result(report["detail"], report["summary"])


def _describe(context, args):
    topic, field = args["topic"], args.get("field", "")
    if ((field and topic == "layers") or (field == "圆数" and topic != "drawing")
            or (topic == "drawing" and field not in ("", "圆数"))):
        raise ToolInputError("此查询范围不支持指定的测量项。")
    report = host.dispatch("assistant_plan", dict(intent="describe", args=args, focus=context["focus"]))
    # 本机完整显示结果。只有用户额外授权时才发送精确坐标和图层名。
    detail = report["detail"]
    if topic == "drawing" or context["details"] or (field in ("半径", "直径", "长度", "周长", "面积")
                                                    and detail.startswith(field + " ") and "\n" not in detail):
        data = {"measurement": detail}
    else:
        data = {"displayed_locally": True, "note": "已在本机展示。未授权坐标与图层明细，可改查单项尺寸。"}
        if topic == "selection":
            data["selected"] = len(cad.context.selection)
    return _result(detail, data, focus=report.get("focus", ""))


def _solids(context, args):
    parts = cad.context.selection
    if not 1 <= len(parts) <= 2 or any(e.type != "3DSOLID" for e in parts):
        raise ToolInputError("请在三维视图选择一个或两个实体。")
    data, rows = {"parts": []}, []
    for index, part in enumerate(parts, 1):
        raw = part.inspect_solid()
        facts = {k: raw[k] for k in ("valid", "solids", "faces", "edges", "vertices", "area", "volume")}
        if context["details"]:
            facts["centroid"] = raw["centroid"]
        data["parts"].append(facts)
        rows.append(f"实体 {index} · 表面积 {raw['area']:.10g} · 体积 {raw['volume']:.10g}")
    if len(parts) == 2:
        first, second = parts
        data["distance"] = first.clearance_to(second)["distance"]
        data["interference"] = first.interferes(second)
        rows.append(f"最小间距 {data['distance']:.10g} · " + ("存在干涉" if data["interference"] else "无体积干涉"))
    return _result("\n".join(rows), data)


def _rule(context):
    rule = context.get("rule")
    if not rule:
        raise ToolInputError("请先在设置的“知识库与规则”中选定检查规则。")
    return rule


def _rule_data(context):
    rule = _rule(context)
    keys = ["scope", "diameter", "tolerance", "gap", "layout"]
    if rule["layout"]:
        keys.extend(("count", "pitch", "angle"))
    if context["details"]:
        keys.extend(("layer", "cx", "cy"))
    return {key: rule[key] for key in keys}


def _knowledge(context, args):
    rule = _rule(context)
    return _result(rule["citation"], _rule_data(context))


def _holes(context, args):
    rule = _rule(context)
    report = host.dispatch("assistant_plan", dict(intent="check", rule=rule))
    return _result(rule["citation"] + "\n" + report["detail"], dict(report["summary"], rule=_rule_data(context)))


def _planner(operation):
    def plan(context, args):
        if operation == "draw_circle":
            if ("radius" in args) == ("diameter" in args):
                raise ToolInputError("半径和直径必须且只能给出一项。")
            if "diameter" in args:
                args["radius"] = args.pop("diameter") / 2
        request = dict(intent=operation, args=args, focus=context["focus"])
        if operation in ("repair", "table", "repair_table"):
            request["rule"] = _rule(context)
        report = host.dispatch("assistant_plan", request)
        detail = report["detail"]
        if "rule" in request:
            rule = request["rule"]
            scope = "手选圆" if rule["scope"] == "selection" else f"图层“{rule['layer']}”"
            action = {"repair": "仅修正孔", "table": "仅更新孔位表", "repair_table": "修正孔并更新孔位表"}[operation]
            detail = f"{action}\n{rule['citation']} · {scope} · Ø{rule['diameter']:g} · 公差 {rule['tolerance']:g}\n{detail}"
        if not report.get("stamp"):
            return _result(detail, dict(report.get("summary", {}), applied=False, no_plan=True))
        # 模型既不能提交也不能指定快照。确认时重新计算同一请求并比较 stamp。
        request["stamp"] = report["stamp"]
        return _result(detail, {}, proposal=dict(request=request, preview=report.get("preview")))
    return plan


_register("read_drawing", "统计当前模型空间的实体类型、数量、图层数和选集数。", _drawing)
_register("describe", "查询图纸、图层、选集、当前对象或圆。drawing 可查圆数。单个对象可指定一个测量项。", _describe,
          {"topic": {"type": "string", "enum": ["drawing", "layers", "selection", "object", "circle"]},
           "field": {"type": "string", "enum": ["半径", "直径", "圆心", "面积", "周长", "长度", "图层", "圆数"]}},
          ("topic",))
_register("inspect_solids", "检查选中的一至两个三维实体的拓扑、表面积和体积。选两个时还检查最小间距和干涉。", _solids)
_register("read_rule", "读取用户在知识库中选定的孔位规范和公差，不能切换或覆盖规范。", _knowledge)
_register("check_holes", "按当前规则检查孔位、直径和净距。blocked 表示需人工处理。", _holes)

# 每个操作独立声明参数，避免使用任意键值的通用命令入口。
def _change(operation, description, properties=None, required=()):
    _register("plan_" + operation, "预览并等待确认。" + description, _planner(operation), properties, required, plan=True)


_change("draw_circle", "绘制二维圆。x、y 为圆心，radius 和 diameter 二选一。省略图层时用 0 层。",
        {**_XY, **_SIZE, "layer": _LAYER}, _XY)
_change("draw_line", "按起点和终点绘制直线。", {**_ENDS, "layer": _LAYER}, _ENDS)
_change("draw_rectangle", "按两个对角点绘制矩形。", {**_ENDS, "layer": _LAYER}, _ENDS)
_change("resize_circle", "修改当前圆。半径、直径、半径倍数 factor、半径增量 delta 四选一。",
        {**_SIZE, "factor": _NUMBER, "delta": _NUMBER})
_change("set_center", "修改当前圆的圆心。", _XY, _XY)
for _op, _label in (("move", "移动"), ("copy", "复制一份")):
    _change(_op, f"按相对位移{_label}一个二维对象。", {"dx": _NUMBER, "dy": _NUMBER, "target": _TARGET}, ("dx", "dy"))
_change("set_layer", "更改当前对象的图层。", {"layer": _LAYER, "target": _TARGET}, ("layer",))
_change("create_layer", "创建图层。", {"layer": _LAYER}, ("layer",))
_change("repair", "按用户选定的规则修正异常孔，不更新表格。")
_change("table", "按实测孔位生成或更新孔位表，不改孔。")
_change("repair_table", "按选定规则修正异常孔并更新孔位表，合并为一次事务。")


def execute(context):
    definition, handler = _TOOLS[context["name"]]
    args = context["arguments"]
    try:
        _validate(definition["parameters"], args)
        return handler(context, args.copy())
    except ToolInputError as error:
        return dict(output=dict(ok=False, error=str(error)), detail=str(error))
    except ValueError as error:
        # 第三方或领域异常可能携带工程信息。只在本机展示首行。
        return dict(output=dict(ok=False, error="请核对选集、知识库适用范围及表格状态。"),
                    detail=str(error).split("\n", 1)[0])
