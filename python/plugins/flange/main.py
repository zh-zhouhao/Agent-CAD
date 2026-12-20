"""FLANGE 在给定圆心绘制带分度圆弧和尺寸的法兰正视图。"""
from math import asin, cos, pi, radians, sin, sqrt

import cad


@cad.command("FLANGE", parameters={
    "x": ("圆心 X", 0, False),
    "y": ("圆心 Y", 0, False),
    "outer": ("法兰外径 D", 160, True),
    "bore": ("内孔直径 d", 64, True),
    "pitch": ("分度圆直径 PCD", 120, True),
    "hole": ("螺栓孔直径", 14, True),
    "count": ("孔数（3 至 64）", 8, True),
    "angle": ("首孔角度（度）", 22.5, False),
})
def flange():
    p = cad.context.parameters
    x, y = p["x"], p["y"]
    outer, bore, pitch, hole = p["outer"], p["bore"], p["pitch"], p["hole"]
    if not 3 <= p["count"] <= 64 or int(p["count"]) != p["count"]:
        raise ValueError("孔数必须是 3 至 64 的整数")
    count = int(p["count"])
    # 先检查内外余量，再以相邻孔心的弦长检查孔间余量。相切也拒绝。
    if not bore + hole < pitch < outer - hole:
        raise ValueError("螺栓孔与内孔或外缘相交，请调整分度圆或直径")
    if pitch * sin(pi / count) <= hole:
        raise ValueError("相邻螺栓孔没有间隙，请减少孔数或孔径")

    angle, step = radians(p["angle"] % 360), 2 * pi / count

    def on_pitch(offset):
        return x + pitch / 2 * cos(angle + offset), y + pitch / 2 * sin(angle + offset)

    doc = cad.context.active_document
    r = outer / 2
    with doc.transaction("法兰正视图"):
        for name in ("法兰轮廓", "螺栓孔", "分度线", "法兰标注"):
            layer = doc.layers.ensure(name)
            if layer.locked or not layer.visible:
                raise ValueError(f"请先显示并解锁图层 {name}")
        cad.draw.circle((x, y), r, layer="法兰轮廓")
        cad.draw.circle((x, y), bore / 2, layer="法兰轮廓")
        first = cad.draw.circle(on_pitch(0), hole / 2, layer="螺栓孔")
        # 分度线在每个孔处断开。用同一个阵列同时旋转孔和圆弧，不额外生成整圆。
        gap = asin(hole / pitch)
        arc = cad.draw.arc(on_pitch(gap), on_pitch(step / 2), on_pitch(step - gap), layer="分度线")
        cad.ops.execute("ARRAYPOLAR", entities=[first, arc], center=(x, y), count=count)
        reach = 1.08 * r
        cad.draw.line((x - reach, y), (x + reach, y), layer="分度线")
        cad.draw.line((x, y - reach), (x, y + reach), layer="分度线")
        cad.draw.dim_linear((x - r, y), (x + r, y), (x, y - 1.2 * r), layer="法兰标注")
        d = bore / (2 * sqrt(2))
        cad.draw.dim_diameter((x, y), (x + d, y + d), layer="法兰标注")
        note = f"{count} × Ø{hole:g}    PCD Ø{pitch:g}    均布"
        cad.draw.text((x - 0.52 * r, y + 1.15 * r), note, height=0.055 * r, layer="法兰标注")
    cad.ops.execute("ZOOM_EXTENTS")
    print(f"法兰外径 {outer:g}，内孔 {bore:g}，{note}")
