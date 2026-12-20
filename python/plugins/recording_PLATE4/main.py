# 由 PythonOda 绘图录制器生成。请在 CAD 宿主中运行。
import cad
from math import isfinite


def draw_recording(
    *,
    insert_x=200,
    insert_y=100,
    length=200,
    height=120,
    diameter=12,
):
    doc = cad.context.active_document
    if doc is None:
        raise RuntimeError("请先打开图纸")
    if not isfinite(insert_x):
        raise ValueError('insert_x 必须是有限数值')
    if not isfinite(insert_y):
        raise ValueError('insert_y 必须是有限数值')
    if not isfinite(length) or length <= 0:
        raise ValueError('length 必须是正的有限数值')
    if not isfinite(height) or height <= 0:
        raise ValueError('height 必须是正的有限数值')
    if not isfinite(diameter) or diameter <= 0:
        raise ValueError('diameter 必须是正的有限数值')

    # 插入点取录制端点、顶点和圆心的最小坐标。孔径单独控制。
    scale_x = length / 100
    scale_y = height / 60

    def point(x, y):
        if scale_x != 1.0 or insert_x != 10:
            x = insert_x + (x - (10)) * scale_x
        if scale_y != 1.0 or insert_y != 20:
            y = insert_y + (y - (20)) * scale_y
        return x, y

    with doc.transaction("回放绘图录制"):
        doc.layers.ensure('外框')
        polyline_1 = cad.draw.polyline([
            point(10, 20),
            point(110, 20),
            point(110, 80),
            point(10, 80),
        ], closed=True, layer='外框')
        doc.layers.ensure('安装孔')
        circle_1 = cad.draw.circle(point(20, 30), diameter / 2, layer='安装孔')
        circle_2 = cad.draw.circle(point(100, 30), diameter / 2, layer='安装孔')
        circle_3 = cad.draw.circle(point(20, 70), diameter / 2, layer='安装孔')
        circle_4 = cad.draw.circle(point(100, 70), diameter / 2, layer='安装孔')


@cad.command('PLATE4', parameters={
    'insert_x': ('插入点 X', 200, False),
    'insert_y': ('插入点 Y', 100, False),
    'length': ('长度 X', 200, True),
    'height': ('高度 Y', 120, True),
    'diameter': ('孔径 1', 12, True),
})
def replay():
    draw_recording(**cad.context.parameters)
