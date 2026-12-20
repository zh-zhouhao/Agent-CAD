"""只读预检。列出同层完全重合的二维直线、圆及短线，输出十六进制句柄。"""
from math import dist

import cad

SHORT_LIMIT = 0.1
DISPLAY_LIMIT = 30


def inspect():
    selected = cad.context.selection
    items = selected or cad.context.active_document.model_space
    seen = {}
    duplicates = short = skipped = 0
    print("选择集" if selected else "模型空间", f"· 同层精确匹配，短线阈值 {SHORT_LIMIT:g}")
    for item in items:
        if item.type not in ("LINE", "CIRCLE") or not item.planar:
            skipped += 1
            continue
        if item.type == "LINE":
            # 归一化方向但不舍入坐标，避免把近邻线当成重合线。
            a, b = sorted((item.start, item.end))
            key = (item.layer, item.type, a, b)
            size = dist(a, b)
            if size < SHORT_LIMIT:
                short += 1
                if short + duplicates <= DISPLAY_LIMIT:
                    print(f"短线 {item.layer}  #{item.id:X}  长度 {size:.6g}")
        else:
            key = (item.layer, item.type, item.center, item.radius)
        if key in seen:
            duplicates += 1
            if short + duplicates <= DISPLAY_LIMIT:
                print(f"重合 {item.layer}  {item.type}  #{seen[key]:X} 和 #{item.id:X}")
        else:
            seen[key] = item.id
    if duplicates + short > DISPLAY_LIMIT:
        print(f"仅显示前 {DISPLAY_LIMIT} 条，汇总包含全部结果")
    print(f"多余重合对象 {duplicates} 个，短线 {short} 条，跳过 {skipped} 个")


if __name__ == "__main__":
    inspect()
