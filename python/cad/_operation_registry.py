"""Agent-CAD 的统一操作注册表。

SDK、插件和 AI 工具都通过这里发布能力描述。注册表只保存元数据和可选执行器，
宿主仍然负责创建 Python 调用边界、文档事务和用户确认。
"""

from copy import deepcopy
import re


class OperationRegistryError(ValueError):
    """表示操作注册表中的名称、Schema 或注册状态不符合要求。"""


class OperationRegistry:
    """保存 SDK、插件和助手操作的定义，并提供稳定的目录查询入口。"""

    _NAME = re.compile(r"[A-Za-z][A-Za-z0-9_.-]{0,127}\Z")

    def __init__(self):
        """创建一个空的操作注册表。"""
        self._definitions = {}

    @staticmethod
    def _schema(parameters):
        """复制并校验操作参数 Schema，防止注册者后续修改目录内容。"""
        if parameters is None:
            parameters = {}
        if not isinstance(parameters, dict):
            raise OperationRegistryError("操作参数定义需要字典")
        schema = deepcopy(parameters)
        if schema.get("type", "object") != "object":
            raise OperationRegistryError("操作参数 Schema 必须是 object")
        schema.setdefault("type", "object")
        schema.setdefault("properties", {})
        schema.setdefault("required", [])
        schema.setdefault("additionalProperties", False)
        if not isinstance(schema["properties"], dict) or not isinstance(schema["required"], list):
            raise OperationRegistryError("操作参数 Schema 的 properties 或 required 无效")
        if schema["additionalProperties"] is not False:
            raise OperationRegistryError("操作参数 Schema 必须禁止未声明字段")
        if any(key not in schema["properties"] for key in schema["required"]):
            raise OperationRegistryError("操作参数 Schema 的 required 字段未在 properties 中声明")
        return schema

    def register(self, name, description, parameters=None, *, category="sdk", source="",
                 ai=False, plan=False, handler=None):
        """注册一个操作，并返回注册后的不可变目录副本。

        name 是稳定的操作标识，description 和 parameters 供模型、插件管理器和文档使用。
        handler 只用于需要 Python 运行时执行的助手或插件操作。
        """
        if not isinstance(name, str) or not self._NAME.fullmatch(name):
            raise OperationRegistryError("操作名称必须以字母开头，最多 128 个字母、数字、下划线、点或短横线")
        if not isinstance(description, str) or not description.strip():
            raise OperationRegistryError(f"操作缺少说明 {name}")
        if name in self._definitions:
            raise OperationRegistryError(f"操作已注册 {name}")
        if not isinstance(category, str) or not category.strip():
            raise OperationRegistryError(f"操作分类无效 {name}")
        if not isinstance(source, str):
            raise OperationRegistryError(f"操作来源无效 {name}")
        if type(ai) is not bool or type(plan) is not bool:
            raise OperationRegistryError(f"操作权限字段无效 {name}")
        definition = {
            "name": name,
            "description": description.strip(),
            "parameters": self._schema(parameters),
            "category": category,
            "source": source or category,
            "ai": ai,
            "plan": plan,
            "handler": handler,
        }
        self._definitions[name] = definition
        return self._public(definition)

    def unregister(self, name):
        """删除一个操作，插件停用时使用本方法清理本次注册。"""
        self._definitions.pop(name, None)

    def get(self, name):
        """按操作名称返回不含执行器的公开定义，找不到时返回 None。"""
        definition = self._definitions.get(name)
        return None if definition is None else self._public(definition)

    def resolve(self, name):
        """按操作名称返回宿主内部定义，供分派器取得 Python handler。"""
        return self._definitions.get(name)

    def _public(self, definition):
        """生成不含 Python 函数对象的操作目录项。"""
        return {key: deepcopy(value) for key, value in definition.items() if key != "handler"}

    def catalog(self, *, ai_only=False, category=None, source=None):
        """返回可序列化的操作目录，可按 AI 标记、分类和来源过滤。"""
        items = []
        for definition in self._definitions.values():
            if ai_only and (not definition["ai"] or definition["handler"] is None):
                continue
            if category is not None and definition["category"] != category:
                continue
            if source is not None and definition["source"] != source:
                continue
            items.append(self._public(definition))
        return items

    def execute(self, name, context):
        """执行已注册且带 handler 的操作，供 Python 宿主统一分派。"""
        definition = self.resolve(name)
        if definition is None:
            raise OperationRegistryError(f"未注册操作 {name}")
        handler = definition["handler"]
        if handler is None:
            raise OperationRegistryError(f"操作没有 Python 执行器 {name}")
        return handler(context)


registry = OperationRegistry()

