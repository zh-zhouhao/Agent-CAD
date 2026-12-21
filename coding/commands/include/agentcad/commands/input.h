#pragma once
#include <QStringList>
#include <agentcad/core/edit.h>
#include <set>

namespace agentcad::input
{
/// 将文本解析成有限实数，格式错误时抛出异常。
/// @param text 数字文本。
double number(const QString &text);
/// 解析逗号分隔的二维坐标。
/// @param text x,y 格式的文本。
Point3d point(const QString &text);
/// 解析空间坐标，并允许省略为零的 Z 分量。
/// @param text x,y 或 x,y,z 格式的文本。
Point3d spatialPoint(const QString &text);
/// 将标准视图命令转换为相机角度。
/// @param name 视图命令名。
std::optional<ViewAngles> viewPreset(const QString &name);
// 解析三维命令并构造编辑请求。返回空值时由调用者继续分派其他命令。
/// 把三维建模命令转换为编辑请求，未匹配时返回空值。
/// @param parts 已拆分的命令词和参数。
/// @param selection 供选集型命令使用的当前选集。
/// @param layer 新建对象的目标图层。
std::optional<Edit> modeling(const QStringList &parts, const std::set<Handle> &selection, const std::wstring &layer);
} // namespace agentcad::input
