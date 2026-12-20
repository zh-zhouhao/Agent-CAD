"""从宿主的“运行脚本”打开。只读取当前文档，不增加撤销记录。"""
from collections import Counter

import cad

doc = cad.context.active_document
if doc is not None:
    print(f"当前文档 {doc.name}，选中 {len(cad.context.selection)} 个实体")
    print("图层", ", ".join(layer.name for layer in doc.layers))
    print("模型空间", dict(Counter(item.type for item in doc.model_space)))
