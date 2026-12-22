# 06　绘图录制与 Python 模板

## 1. 功能定位

绘图录制器把一次手工绘图转换成可阅读、可修改、可重复运行的 Python。首版模板只提取四类参数：

| 参数 | 含义 |
| --- | --- |
| `insert_x` | 模板插入点 X |
| `insert_y` | 模板插入点 Y |
| `length` / `W` | 模板长度 |
| `height` / `H` | 模板高度 |

其他几何关系按录制结果保留。录制器不会自动把任意尺寸都变成参数。

## 2. 使用流程

```text
Ctrl+Shift+M
└─ 开始录制
   ├─ 在画布中绘图
   ├─ 停止录制
   ├─ 查看 Python 预览
   ├─ 调整 X / Y / W / H
   └─ 回放、导出或发布插件
```

建议在空白图先回放，再在真实图纸使用。回放失败时应整批回滚。

## 3. 生成的脚本

```python
import cad

def draw_recording(insert_x=0, insert_y=0, length=120, height=70):
    doc = cad.context.active_document
    with doc.transaction("录制模板"):
        cad.draw.rectangle(
            (insert_x, insert_y),
            (insert_x + length, insert_y + height),
            layer="零件",
        )
        for x in (insert_x + 15, insert_x + length - 15):
            for y in (insert_y + 15, insert_y + height - 15):
                cad.draw.circle((x, y), 6, layer="孔")
```

导出的脚本可以从 Python 控制台运行，也可以作为插件入口继续维护。模板参数应使用明确的变量名，避免把旧图纸句柄写入新图。

## 4. 回放和跨图

回放前重新建立当前图纸上下文。新建对象在本次事务中用局部变量保存，已有对象通过当前选集或明确的几何条件重新查找。不要依据旧图纸的对象句柄直接修改其他文件中的对象。

## 5. 发布为插件

```text
录制预览
└─ DrawingTemplate
   ├─ 生成 Python 源码
   ├─ 写入插件入口和 plugin.json
   └─ PluginManager 加载
      └─ 注册 PLATE4 等同步命令
```

发布后的命令可以在 CAD 命令栏运行，参数对话框接收本次的 `X/Y/W/H`。插件的加载失败和清理规则见 `08`。

## 6. 验收

- [ ] 同一模板在空白图中可以重复运行。
- [ ] 修改 `X/Y/W/H` 后，轮廓和孔位随模板移动或缩放。
- [ ] 脚本执行失败时不残留半成品。
- [ ] 一次回放对应一次撤销。
- [ ] 旧图纸对象不会被错误句柄修改。
- [ ] 导出脚本可以脱离录制器直接运行。

## 7. 相关代码

```text
coding/app/recording/recording_window.cpp  录制器界面
coding/app/recording/drawing_template.cpp  参数和源码生成
python/cad/_recording.py                   录制步骤转 Python
coding/app/tests/recording_test.cpp        回放和模板测试
```
