# 08　Python 插件与脚本案例

## 1. 插件和脚本怎么选

| 方式 | 适合场景 | 入口 |
| --- | --- | --- |
| 脚本 | 一次性处理、批量生成、验证算法 | `Ctrl+Shift+R` |
| `cad.command` 插件 | 需要命令名和参数对话框的业务功能 | CAD 命令栏 |
| `cad.operation` 插件 | 需要进入 AI 工具目录的业务能力 | AI 工具调用 |

## 2. 插件清单

每个插件目录至少包含 `plugin.json` 和入口文件。清单需要声明 `id`、`name`、`version`、`api_version` 和目录内的 `entry`。

```json
{
  "id": "flange",
  "name": "法兰工具",
  "version": "1.0.0",
  "api_version": 1,
  "entry": "main.py"
}
```

## 3. 生命周期

```text
插件管理器
└─ 读取 plugin.json
   ├─ 校验路径、版本和保留名称
   ├─ 创建本次 pending 注册批次
   ├─ 执行入口文件
   │  ├─ cad.command
   │  └─ cad.operation
   ├─ 入口成功 → 一次性发布本次注册
   └─ 入口失败 → 清理本次注册，保留其他插件
```

停用插件会移除该插件来源的命令和动态操作。重新启用会重新加载入口。插件入口没有当前文档保证，真正执行命令时再读取 `cad.context.active_document`。

## 4. 案例清单

| 案例 | 位置 | 作用 |
| --- | --- | --- |
| 三维安装板 | `python/examples/mounting_plate_3d.py` | 拉伸轮廓、创建圆柱、差集切孔、检查实体 |
| 阶梯轴 | `python/examples/stepped_shaft.py` | 生成多段旋转体和二维参考图 |
| 标注安装板 | `python/examples/dimensioned_plate.py` | 轮廓、文字、尺寸和块的组合 |
| 图纸检查 | `python/examples/check_geometry.py` | 检查重合曲线、短线和异常几何 |
| 曲线统计 | `python/examples/curve_lengths.py` | 按图层汇总长度 |
| 法兰插件 | `python/plugins/flange` | 生成法兰和孔系 |
| 孔工具插件 | `python/plugins/hole_tools` | 中心标记和孔位表 |
| 块工具插件 | `python/plugins/block_tools` | 统计和编号块插入 |
| 柱网插件 | `python/plugins/column_grid` | 生成带行列标识的柱网 |
| 四孔板插件 | `python/plugins/recording_PLATE4` | 录制模板发布的参数化命令 |

## 5. 插件命令示例

```python
import cad

@cad.command(
    "ADD_HOLE",
    description="在当前图纸创建定位孔",
    parameters={"diameter": ("孔径", 10, True)},
)
def add_hole():
    diameter = cad.context.parameters["diameter"]
    with cad.context.active_document.transaction("插件绘制孔"):
        cad.draw.circle((20, 20), diameter / 2, layer="HOLES")
```

## 6. 插件开发检查

1. 入口文件只负责注册命令和操作，不在导入时修改当前图纸。
2. 参数在命令执行前校验，函数内部仍要验证图层和选集。
3. 修改图纸的逻辑使用事务，失败时不留下半成品。
4. 停用和加载失败都要确认注册表没有残留。
5. 为命令、回滚、重复加载和保存重开补测试。

详细注册表规则见 `14`。插件案例测试位于 `coding/app/tests/examples_test.cpp`。
