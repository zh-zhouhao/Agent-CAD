# 05　Python 交互控制台

## 1. 输入方式

Agent-CAD 的 Python 控制台是独立停靠面板，不和 CAD 原生命令栏混用。

| 输入区 | 操作 | 适合场景 |
| --- | --- | --- |
| 单行输入 | 输入一行后按 `Enter` | 查询变量、试一个 API、执行短命令 |
| 多行编辑区 | 粘贴代码后按 `Ctrl+Enter` | 绘制零件、循环、事务和函数定义 |
| 脚本文件 | `Ctrl+Shift+R` 或 Python 菜单 | 可重复运行的业务脚本 |

单行和多行会话共享当前图纸的交互变量。脚本文件和插件使用自己的模块执行上下文。

## 2. 最小示例

```python
import cad

r = 8
cad.draw.circle((20, 20), r)
cad.ops.execute("ZOOM_EXTENTS")
```

查询当前图纸：

```python
doc = cad.context.active_document
print(doc.name)
print(len(list(doc.model_space)))
print([layer.name for layer in doc.layers])
print(len(cad.context.selection))
```

## 3. 推荐的事务写法

```python
import cad

doc = cad.context.active_document
with doc.transaction("创建零件"):
    doc.layers.ensure("零件")
    base = cad.draw.rectangle((0, 0), (120, 80), layer="零件")
    hole = cad.draw.circle((60, 40), 10, layer="零件")
    cad.ops.execute("MOVE", entities=[hole], delta=(5, 0))
```

事务内的多个操作形成一个撤销单元。异常会阻止提交，但外部文件写入、网络请求和 Python 全局变量不会回滚。

## 4. 脚本和插件

脚本适合一次性或批量操作。插件适合需要命令名、参数对话框和重复使用的业务能力。插件的清单和生命周期见 `08`。

```python
import cad

@cad.command("ADD_HOLE", parameters={"diameter": ("孔径", 10, True)})
def add_hole():
    diameter = cad.context.parameters["diameter"]
    with cad.context.active_document.transaction("绘制孔"):
        cad.draw.circle((20, 20), diameter / 2)
```

## 5. 报错和撤销

控制台显示 Python 异常的首行和业务诊断。遇到错误时：

1. 先确认当前文档和图层状态。
2. 读取 `cad.context.selection`，不要假设旧选集仍然有效。
3. 把复杂脚本拆成只读查询、预览和一次写入。
4. 检查模型是否产生修改，再用 `Ctrl+Z` 验证事务边界。

## 6. 运行边界

- 宿主嵌入 CPython 3.13，公开模块是 `cad`。
- `cad.draw`、`cad.ops` 和对象属性写入都经过宿主校验。
- Python 不是安全沙箱。只运行可信脚本，脚本可以访问当前用户权限范围内的资源。
- 当前脚本侧不负责打开、关闭、覆盖保存文档，文件操作由宿主界面完成。
- 运行耗时脚本会占用 UI 线程，暂不适合长时间计算或网络等待。

## 7. 相关代码

```text
coding/app/scripting/python_console.cpp  控制台界面
coding/app/scripting/script_controller.cpp  Python 生命周期和宿主调用
python/cad/_console.py  单行/多行请求分派
python/cad/__init__.py  公开 SDK
coding/python/engine.cpp  C++/Python 绑定
```
