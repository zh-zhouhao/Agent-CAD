"""把宿主提交的绘图和建模编辑转换为可独立阅读的 cad 脚本。预览阶段不访问图纸。"""
from collections import Counter, defaultdict
from math import isfinite


def _number(value, positive=False):
    """内部辅助函数 _number，负责完成本模块的校验或数据转换。"""
    if isinstance(value, bool) or not isinstance(value, (float, int)) or not isfinite(value):
        raise ValueError("参数需要有限数值")
    if positive and value <= 0:
        raise ValueError("尺寸必须大于零")
    return value


def _parameters(steps, values):
    """内部辅助函数 _parameters，负责完成本模块的校验或数据转换。"""
    rows = []
    points = [p for step in steps if step["op"] in ("line", "circle", "polyline", "arc", "box", "cylinder", "sphere")
              for p in step["points"]]
    # 有主体轮廓时，标注界线与文字不能改变 W、H 的测量范围。
    if not points:
        points = [p for s in steps for p in s.get("points", ())]
    # 圆弧不能做非等比拉伸。旋转与非等比缩放也不能交换顺序。
    stretch = not any(s["op"] in ("arc", "rotate", "rotate3d", "polar", "mirror", "define_block", "insert") for s in steps)

    def add(key, label, original, positive=False):
        """执行 add 操作，并返回调用方需要的结果。"""
        value = _number(values.get(key, original), positive)
        rows.append(dict(key=key, label=label, original=original, value=value, positive=positive))

    if points:
        xs, ys = zip(*points)
        add("insert_x", "插入点 X", min(xs))
        add("insert_y", "插入点 Y", min(ys))
        if stretch and max(xs) > min(xs):
            add("length", "长度（W）", max(xs) - min(xs), True)
        if stretch and max(ys) > min(ys):
            add("height", "高度（H）", max(ys) - min(ys), True)
    if set(values) - {row["key"] for row in rows}:
        raise ValueError("录制参数已失效，请重新生成预览")
    return rows


def _external(steps):
    """确定外部引用的角色。只有同类型的操作完全可互换，才允许按组匹配。"""
    local = set()
    roles = {}
    uses = defaultdict(list)
    for s in steps:
        ref = s.get("ref")
        if ref is not None and ref not in local:
            if not s["type"]:
                raise ValueError("无法识别录制前的对象类型")
            roles.setdefault(ref, s["type"])
            # 比较每个对象承担的操作，含 COPY 结果变量，不能猜测两个不同用途的圆。
            uses[ref].append({k: v for k, v in s.items() if k != "ref"})
        if "out" in s:
            local.add(s["out"])
    first = {}
    ambiguous = any(first.setdefault(kind, uses[ref]) != uses[ref] for ref, kind in roles.items())
    return roles, ambiguous


def _binding(roles, ambiguous, names):
    """内部辅助函数 _binding，负责完成本模块的校验或数据转换。"""
    if not roles:
        return []
    kinds = tuple(roles.values())
    required = "、".join(f"{kind} × {count}" for kind, count in Counter(kinds).items())
    lines = [f"expected = {kinds!r}", "if targets is None:"]
    if ambiguous:
        lines.append('    raise ValueError("同类对象用途不同，请用 targets 参数明确指定对象顺序")')
    else:
        lines += [
            "    selected = list(cad.context.selection)",
            "    if sorted(e.type for e in selected) != sorted(expected):",
            f"        raise ValueError({('请先在当前图纸准确选择 ' + required)!r})",
            "    targets = []",
            "    for kind in expected:",
            "        item = next(e for e in selected if e.type == kind)",
            "        targets.append(item)",
            "        selected.remove(item)",
        ]
    lines += [
        "targets = tuple(targets)",
        "if (tuple(e.type for e in targets) != expected",
        "        or len({e.id for e in targets}) != len(expected)):",
        '    raise ValueError("回放对象类型、顺序或数量不符，不能重复指定同一对象")',
    ]
    for i, ref in enumerate(roles):
        names[ref] = f"target_{i + 1}"
        lines.append(f"{names[ref]} = targets[{i}]")
    return lines


def _transform(rows):
    """内部辅助函数 _transform，负责完成本模块的校验或数据转换。"""
    original = {p["key"]: p["original"] for p in rows}
    if "insert_x" not in original:
        return []
    scales = []
    for axis, size in (("x", "length"), ("y", "height")):
        ratio = f"{size} / {original[size]!r}" if size in original else "1.0"
        scales.append(f"scale_{axis} = {ratio}")
    lines = ["# 插入点取录制端点、顶点和圆心的最小坐标。圆半径保持录制值。", *scales, "",
             "def point(x, y):"]
    for axis in "xy":
        base = original["insert_" + axis]
        # 默认参数下直接保留原坐标，避免大坐标减去基点再相加造成精度损失。
        lines += [f"    if scale_{axis} != 1.0 or insert_{axis} != {base!r}:",
                  f"        {axis} = insert_{axis} + ({axis} - ({base!r})) * scale_{axis}"]
    return lines + ["    return x, y"]


def _operations(steps, names, transform):
    """内部辅助函数 _operations，负责完成本模块的校验或数据转换。"""
    layers = set()
    counts = Counter()
    lines = []

    def point(p):
        """执行 point 操作，并返回调用方需要的结果。"""
        return ("point" if transform else "") + repr(tuple(p))

    for s in steps:
        op = s["op"]
        if "layer" in s:
            layer = s["layer"]
            if layer not in layers:
                # 图层名只能作为 Python 字面量写入，不能拼进变量名、注释或可执行语句。
                lines.append(f"doc.layers.ensure({layer!r})")
                layers.add(layer)
        if op == "layer":
            continue
        if "out" in s:
            counts[op] += 1
            name = f"{op}_{counts[op]}"
            names[s["out"]] = name
        if "ref" in s:
            target = names[s["ref"]]
        if op in ("line", "circle", "polyline", "arc"):
            args = ", ".join(map(point, s["points"]))
            if op == "circle":
                # 模板只调整位置和轴向跨度，保留每个圆各自的原始半径。
                args += f", {_number(s['radius'], True)!r}"
            elif op == "polyline":
                vertices = ",\n            ".join(map(point, s["points"]))
                args = f"[\n            {vertices},\n        ], closed={s['closed']!r}"
            lines.append(f"{name} = cad.draw.{op}({args}, layer={layer!r})")
        elif op in ("box", "cylinder", "sphere"):
            at = point(s["points"][0])
            args = [repr(_number(size, True)) for size in s["sizes"]]
            # W、H 只改变 XY 布局，球径、孔径和板厚保持原值。
            if op == "box" and transform:
                args[0] += " * scale_x"
                args[1] += " * scale_y"
            lines.append(f"{name} = cad.draw.{op}((*{at}, {_number(s['z'])!r}), "
                         f"{', '.join(args)}, layer={layer!r})")
        elif op == "extrude":
            lines.append(f"{name} = cad.draw.extrude({target}, {_number(s['height'])!r}, layer={layer!r})")
        elif op == "combine":
            # 回放会消耗工具体，不允许据旧图纸的句柄或选集顺序推断参与运算的实体。
            operands = [names.get(s[role]) for role in ("target", "tool")]
            if any(not item or item.startswith("target_") for item in operands):
                raise ValueError("请从创建主体和工具体开始录制布尔运算")
            if s["kind"] not in ("UNION", "SUBTRACT", "INTERSECT"):
                raise ValueError("无法识别布尔操作")
            lines.append(f'cad.ops.execute({s["kind"]!r}, target={operands[0]}, tool={operands[1]})')
        elif op in ("text", "set_text"):
            args = f"{s['text']!r}, height={s['height']!r}, rotation={s['rotation']!r}"
            if op == "text":
                lines.append(f"{name} = cad.draw.text({point(s['points'][0])}, {args}, layer={layer!r})")
            else:
                lines.append(f"{target}.set_text({args})")
        elif op in ("dim_aligned", "dim_linear"):
            args = ", ".join(map(point, s["points"]))
            if op == "dim_linear":
                args += f", angle={s['angle']!r}"
            lines.append(f"{name} = cad.draw.{op}({args}, layer={layer!r})")
        elif op in ("dim_radius", "dim_diameter"):
            # 圆心随模板移动，弦点相对圆心的向量和半径固定。
            dx, dy = s["chord"]
            lines.append(f"cx, cy = {point(s['points'][0])}")
            lines.append(f"{name} = cad.draw.{op}((cx, cy), (cx + ({dx!r}), cy + ({dy!r})), "
                         f"leader={s['leader']!r}, layer={layer!r})")
        elif op == "define_block":
            if any(k not in names or names[k].startswith("target_") for k in s["members"]):
                raise ValueError("录制创建块时，请从绘制块成员开始录制")
            members = ", ".join(names[k] for k in s["members"])
            lines.append(f"doc.blocks.define({s['name']!r}, {point(s['base'])}, [{members}])")
        elif op == "insert":
            lines.append(f"{name} = doc.blocks.insert({s['name']!r}, {point(s['points'][0])}, "
                         f"scale={s['scale']!r}, rotation={s['rotation']!r}, layer={layer!r})")
        elif op == "mirror":
            lines.append(f'{name} = cad.ops.execute("MIRROR", entities=[{target}], '
                         f'first={point(s["first"])}, second={point(s["second"])}).entity')
        elif op == "polar":
            lines.append(f'{name} = cad.ops.execute("ARRAYPOLAR", entities=[{target}], '
                         f'center={point(s["base"])}, count=2, angle={s["angle"]!r}).entity')
        elif op in ("move", "copy"):
            x, y = s["delta"]
            delta = f"({x!r} * scale_x, {y!r} * scale_y)" if transform else repr((x, y))
            if "dz" in s:
                delta = f"(*{delta}, {_number(s['dz'])!r})"
            call = f'cad.ops.execute("{op.upper()}", entities=[{target}], delta={delta})'
            lines.append(f"{name} = {call}.entity" if op == "copy" else call)
        elif op == "scale3d":
            factors = tuple(_number(f, True) for f in s["factors"])
            lines.append(f'cad.ops.execute("SCALE3D", target={target}, factors={factors!r})')
        elif op == "rotate3d":
            first = f"(*{point(s['first'][:2])}, {_number(s['first'][2])!r})"
            second = f"(*{point(s['second'][:2])}, {_number(s['second'][2])!r})"
            lines.append(f'cad.ops.execute("ROTATE3D", target={target}, first={first}, '
                         f'second={second}, angle={_number(s["angle"])!r})')
        elif op == "rotate":
            lines.append(f'cad.ops.execute("ROTATE", entities=[{target}], base={point(s["base"])}, angle={s["angle"]!r})')
        elif op == "change":
            lines.append(f"{target}.layer = {layer!r}")
        elif op in ("start", "end", "center"):
            lines.append(f"{target}.{op} = {point(s['value'])}")
        elif op == "radius":
            lines.append(f"{target}.radius = {_number(s['radius'], True)!r}")
        elif op == "erase" and not target.startswith("target_"):
            lines.append(f"{target}.delete()")
        else:
            raise ValueError(f"无法安全转换操作 {op}，已停止导出")
    if any(s["op"] in ("box", "cylinder", "sphere", "extrude") for s in steps):
        lines.append('cad.ops.execute("VISO")')
    return lines


def build(request):
    """根据录制请求生成可执行的 Python 模板或插件源码。"""
    steps = request["steps"]
    if not steps:
        raise ValueError("没有可回放的编辑")
    rows = _parameters(steps, request.get("values", {}))
    roles, ambiguous = _external(steps)
    names = {}
    args = [f"{p['key']}={p['value']!r}" for p in rows]
    if roles:
        args.append("targets=None")
    signature = "*, " + ", ".join(args) if args else ""
    if len(signature) > 56:
        signature = "\n    *,\n    " + ",\n    ".join(args) + ",\n"
    body = ["doc = cad.context.active_document", "if doc is None:",
            '    raise RuntimeError("请先打开图纸")']
    body += _binding(roles, ambiguous, names)
    for row in rows:
        key = row["key"]
        check = f" or {key} <= 0" if row["positive"] else ""
        rule = "正的有限数值" if row["positive"] else "有限数值"
        body += [f"if not isfinite({key}){check}:",
                 f"    raise ValueError('{key} 必须是{rule}')"]
    transform = _transform(rows)
    if transform:
        body += ["", *transform]
    body += ["", 'with doc.transaction("回放绘图录制"):']
    body += ["    " + line for line in _operations(steps, names, bool(transform))]
    source = ["# 由 Agent-CAD 绘图录制器生成。请在 CAD 宿主中运行。", "import cad"]
    if rows:
        source.append("from math import isfinite")
    source += ["", "", f"def draw_recording({signature}):"]
    source += ["    " + line if line else "" for line in body]
    source += ["", ""]
    if request.get("command"):
        if ambiguous:
            raise ValueError("同类型目标用途不同，需在脚本里明确传入 targets，不能直接注册无参数命令")
        if rows:
            source.append(f'@cad.command({request["command"]!r}, parameters={{')
            for p in rows:
                source.append(f"    {p['key']!r}: ({p['label']!r}, {p['value']!r}, {p['positive']!r}),")
            source += ["})", "def replay():", "    draw_recording(**cad.context.parameters)"]
        else:
            source += [f'@cad.command({request["command"]!r})', "def replay():", "    draw_recording()"]
    else:
        source += ['if __name__ == "__main__":', "    draw_recording()"]
    code = "\n".join(source) + "\n"
    compile(code, "<绘图录制>", "exec", dont_inherit=True)
    return dict(source=code, parameters=rows, targets=list(roles.values()), ambiguous=ambiguous)
