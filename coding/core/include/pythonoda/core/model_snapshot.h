#pragma once

#include <cstdint>
#include <map>
#include <pythonoda/core/geometry.h>
#include <string>
#include <variant>

namespace pythonoda
{
// Handle 只在一张图内标识对象。跨会话写入前还须检查文档身份，不能把它当成全局 ID。
using Handle = std::uint64_t;

// 属性面板、校验诊断统一使用大写十六进制句柄，保留完整的 64 位标识。
[[nodiscard]] std::string formatHandle(Handle handle);

struct LayerInfo
{
    bool locked = false;
    bool off = false;
    bool frozen = false;
};

struct EntityInfo
{
    std::wstring type;
    std::wstring layer;
    std::variant<std::monostate, Line, Circle, Arc, Polyline> geometry;
    double thickness = 0;
    bool visible = true;
    bool planar() const;
    // 统一录制器、选集匹配和 Python 代理的类型名。原始 SDK 类名保留给属性面板与保真校验。
    [[nodiscard]] std::wstring scriptType() const;
};

// 用于诊断、属性展示和副本校验。数据库始终由 SDK 持有，禁止用这个有限快照重建整图。
struct ModelSnapshot
{
    int insertionUnits = 0;
    std::wstring currentLayer;
    std::map<std::wstring, LayerInfo> layers;
    std::map<Handle, EntityInfo> entities;

    // 视口选集、捕捉与绘制预览共用同一可见性规则。锁定层仍允许查看和捕捉。
    bool visible(Handle handle) const;
};

// 按持久句柄比较，允许遍历次序变化。返回空串表示已采集的属性一致。
[[nodiscard]] std::string firstDifference(const ModelSnapshot &expected, const ModelSnapshot &actual);
} // namespace pythonoda
