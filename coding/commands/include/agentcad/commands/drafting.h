#pragma once
#include <agentcad/core/edit.h>

namespace agentcad::drafting
{
// 计算制图操作需要的编辑批次。调用者可以用它做预览，也可以交给会话统一提交。
using Batch = std::vector<Edit>;
using Handles = std::vector<Handle>;
/// 生成选集沿指定轴镜像的编辑批次。
/// @param ids 待镜像实体。
/// @param a 轴线上第一点。
/// @param b 轴线上第二点。
Batch mirror(const Handles &ids, Point3d a, Point3d b);
/// 为矩形阵列逐个生成副本，保留原件所在位置。
/// @param ids 源实体句柄。
/// @param rows 总行数。
/// @param columns 总列数。
/// @param dx 列沿 X 的间距。
/// @param dy 行沿 Y 的间距。
Batch rectangular(const Handles &ids, int rows, int columns, double dx, double dy);
/// 生成绕基点布置的环形阵列副本。
/// @param ids 源实体句柄。
/// @param base 阵列中心。
/// @param count 包括原件的总实例数。
/// @param degrees 有符号阵列角度，单位为度。
Batch polar(const Handles &ids, Point3d base, int count, double degrees);
/// 把点选的一端延长到最近有效边界，生成几何替换请求。
/// @param model 模型快照。
/// @param target 待延伸直线的句柄。
/// @param edges 候选边界句柄。
/// @param pick 用于判断延伸端的拾取点。
Batch extend(const ModelSnapshot &model, Handle target, const Handles &edges, Point3d pick);
/// 按拾取侧裁切或延伸两条直线，并在切点间生成圆角。
/// @param model 模型快照。
/// @param a 第一条直线句柄。
/// @param pickA 第一条直线上要保留的一侧。
/// @param b 第二条直线句柄。
/// @param pickB 第二条直线上要保留的一侧。
/// @param radius 圆角半径，零表示直接接合。
Batch fillet(const ModelSnapshot &model, Handle a, Point3d pickA, Handle b, Point3d pickB, double radius);
} // namespace agentcad::drafting
