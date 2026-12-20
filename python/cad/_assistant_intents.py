"""能精确匹配的常用短句在本地处理，其他自然语言交给网关，二者共用同一预览和确认。"""
import re


_NUMBER = r"[+-]?(?:\d+(?:\.\d*)?|\.\d+)"
_POINT = rf"\(({_NUMBER}),({_NUMBER})\)"
_OBJECT = r"(?:这个圆|该圆|这个对象|它|刚才的圆|刚画的圆|此圆|这个|圆)"
_PREFIX = rf"(?:把|将)?(?:{_OBJECT}的?)?再?"


def _circle(s, draft):
    # 只续接同图纸、同版本的纯参数回答。新任务不沿用前一条未完成指令的尺寸。
    start = re.fullmatch(r"(?:画|绘制)(?:一个|个)?(?:(半径|直径)(?:为|是)?(" + _NUMBER + r")的)?圆(.*)", s)
    args = {}
    if start:
        if start[1]:
            args["radius"] = float(start[2]) / (2 if start[1] == "直径" else 1)
        s = start[3].lstrip(",")
    elif draft and draft.get("kind") == "circle":
        if s in ("取消", "算了", "不画了"):
            return "reply", {"detail": "已取消画圆。"}
        args = {k: draft[k] for k in ("x", "y", "radius") if k in draft}
    else:
        return None
    match = re.fullmatch(r"(?:(?:圆心(?:在|是|为)?)?(原点|" + _POINT + r"))?"
                         r"(?:,?(半径|直径)(?:为|是)?(" + _NUMBER + r"))?", s)
    if not match or (match[4] and "radius" in args and start):
        return None
    if match[1]:
        args["x"], args["y"] = (0, 0) if match[1] == "原点" else (float(match[2]), float(match[3]))
    if match[4]:
        args["radius"] = float(match[5]) / (2 if match[4] == "直径" else 1)
    if "radius" in args and args["radius"] <= 0:
        raise ValueError("半径或直径必须大于零，请重新给出绘圆参数。")
    if "x" in args and "radius" in args:
        return "draw_circle", dict(args, layer="0")
    prompt = ("半径是多少？可以回复“半径 15”或“直径 30”。" if "x" in args else
              "圆心在哪里？可以回复“原点”或“(50, 30)”。" if "radius" in args else
              "请告诉我圆心和半径，例如“圆心 (50, 30)，半径 15”。也可以分开说。")
    return "clarify", dict(args, kind="circle", detail=prompt)


def route(text, draft=None):
    # 只匹配整句。带否定、条件或复合要求时不能抽出其中的一个动词直接操作。
    if re.search(r"\d\s+\d", text):
        return None
    compact = re.sub(r"\s+", "", text.translate(str.maketrans("（），？", "(),?"))).rstrip("。！!")
    s = re.sub(r"^(?:麻烦|请)?(?:帮我|给我)?", "", compact)
    q = s.rstrip("?")
    if q in ("你能做什么", "你可以做什么", "你能干什么", "你会什么", "使用帮助", "帮助"):
        return "reply", {"detail": "可以问“图纸概况”、说“画个圆”，或点选对象后说“向右移动 10”。\n"
                         "也可以改圆的尺寸、画直线或矩形、复制、改层、检查孔位和制表。改图前会先请你确认。"}
    if re.fullmatch(r"(?:当前|这张)?(?:图纸?|模型空间)(?:里|中|上)?(?:一共|总共)?有(?:多少|几)个圆", q):
        return "describe", {"topic": "drawing", "field": "圆数"}
    if q in ("图纸概况", "当前图纸", "图纸统计", "图里有什么", "当前图纸有哪些对象"):
        return "describe", {"topic": "drawing"}
    if q in ("有哪些图层", "图层列表", "列出图层", "列出所有图层", "当前图纸有哪些图层"):
        return "describe", {"topic": "layers"}
    if q in ("当前选集", "我选中了什么", "选中了什么", "查看选集", "选中对象的信息"):
        return "describe", {"topic": "selection"}
    if q in ("查看对象", "对象信息", "这个对象的属性", "它的属性", "这是什么"):
        return "describe", {"topic": "object"}
    if q in ("它有多长", "有多长", "这条线有多长"):
        return "describe", {"topic": "object", "field": "长度"}
    match = re.fullmatch(rf"(?:查看|查询|告诉我|测量|算一下)?(?:{_OBJECT}的?)?(?:现在的?|当前的?)?"
                         r"(半径|直径|面积|周长|圆心|圆心坐标|尺寸|长度|图层|属性)(?:是?多少|是多少了|多大|在哪|在哪里|呢|是什么)?", q)
    if match:
        topic = "circle" if re.search("半径|直径|圆心|圆的", q) else "object"
        return "describe", {"topic": topic, "field": match[1]}
    if s.endswith("?"):
        return None
    if q in ("检查孔位", "检查当前图的孔位", "检查法兰孔位", "生成孔位表", "重新生成孔位表", "修正孔位", "修正孔位并制表"):
        return {"生成孔位表": "table", "重新生成孔位表": "table", "修正孔位": "repair",
                "修正孔位并制表": "repair_table"}.get(q, "check"), {}
    if re.fullmatch(_PREFIX + r"(?:半径|直径)?(?:减半|缩小一半|缩小到一半|变成一半|缩小50%)", s):
        return "resize_circle", {"factor": 0.5}
    if re.fullmatch(_PREFIX + r"(?:半径|直径)?(?:翻倍|加倍|放大一倍|变成两倍)", s):
        return "resize_circle", {"factor": 2}
    match = re.fullmatch(_PREFIX + rf"(半径|直径)(改为|改成|设为|设置为|变成|调到|增加|加|减少|减)({_NUMBER})", s)
    if match:
        what, verb, value = match.groups()
        n = float(value)
        if verb in ("增加", "加", "减少", "减"):
            return "resize_circle", {"delta": n * (-1 if verb in ("减少", "减") else 1) / (2 if what == "直径" else 1)}
        return "resize_circle", {"radius" if what == "半径" else "diameter": n}
    match = re.fullmatch(_PREFIX + rf"(?:半径|直径)?(?:缩放到|改为原来的|放大到|缩小到)({_NUMBER})(倍|%)", s)
    if match:
        return "resize_circle", {"factor": float(match[1]) / (100 if match[2] == "%" else 1)}
    match = re.fullmatch(_PREFIX + r"圆心(?:移动到|移到|改成|设为|改为)" + _POINT, s)
    if match:
        return "set_center", dict(x=float(match[1]), y=float(match[2]))
    match = re.fullmatch(_PREFIX + rf"(?:向|往)([上下左右])(?:平移|移动|移|复制)({_NUMBER})(?:个单位)?", s)
    if match:
        direction, amount = match.groups()
        if float(amount) < 0:
            raise ValueError("已指定方向，请输入正的距离。")
        d = float(amount) * (-1 if direction in "左下" else 1)
        return ("copy" if "复制" in s else "move"), dict(dx=d if direction in "左右" else 0,
                                                         dy=d if direction in "上下" else 0,
                                                         target="circle" if "圆" in s else "auto")
    # 层名保留内部空格，避免将不同层名合并。
    match = re.fullmatch(r"(?:请|帮我)?(新建图层|创建图层|把它移到图层|改到图层|移至图层)\s*[“「]?([\w .-]+)[”」]?[。！!]?", text.strip())
    if match:
        return "create_layer" if match[1] in ("新建图层", "创建图层") else "set_layer", dict(layer=match[2].strip())
    match = re.fullmatch(r"(?:画|绘制)(?:一个|一条)?(直线|矩形),?(?:从|起点)?" + _POINT + r"(?:到|至|,|和)" + _POINT, s)
    if match:
        return ("draw_line" if match[1] == "直线" else "draw_rectangle"), dict(
            zip(("x1", "y1", "x2", "y2"), map(float, match.groups()[1:])))
    return _circle(s, draft)
