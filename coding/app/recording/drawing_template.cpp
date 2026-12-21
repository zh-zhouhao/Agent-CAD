#include "recording/drawing_template.h"
#include "scripting/script_controller.h"
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTemporaryDir>

namespace agentcad
{
namespace
{
/// 将 JSON 对象编码为供宿主动作传输的紧凑文本。
/// @param obj 待编码的对象。
QString json(const QJsonObject &obj)
{
    return QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact));
}

/// 将模型点的二维坐标编码为 JSON 数组。
/// @param p 原模型点。
QJsonArray xy(Point3d p)
{
    return {p.x, p.y};
}

// 只把本次录制的局部编号交给生成器。句柄保持完整的 64 位精度，不写入脚本或插件。
/// 把录制操作转换成使用局部引用的脚本生成步骤。
/// @param recording 会话录制记录。
QJsonArray describe(const Recording &recording)
{
    QJsonArray steps;
    std::map<Handle, int> symbols;
    // 为原图实体分配或复用模板内部编号。
    // 参数 id 为原图实体句柄。
    auto symbol = [&](Handle id) { return symbols.emplace(id, int(symbols.size() + 1)).first->second; };
    for (const auto &command : recording)
        for (const auto &entry : command.edits)
        {
            QJsonObject step;
            // 写入模板步骤的来源引用和实体类型。
            // 参数 id 为当前步骤引用的实体句柄。
            auto ref = [&](Handle id)
            {
                step["ref"] = symbol(id);
                step["type"] = QString::fromStdWString(entry.sourceType);
            };
            // 写入创建步骤的操作、输出编号、图层和坐标。
            // 参数 op 为创建操作名称，layer 为目标图层名，points 为创建操作所需的 JSON 点列。
            auto create = [&](const char *op, const std::wstring &layer, const QJsonArray &points)
            {
                step["op"] = op;
                step["out"] = symbol(entry.result);
                step["layer"] = QString::fromStdWString(layer);
                step["points"] = points;
            };
            std::visit(
                // 按编辑类型生成对应的模板步骤、参数与句柄引用。
                // 参数 edit 为单条已录制编辑。
                [&](const auto &edit)
                {
                    using T = std::decay_t<decltype(edit)>;
                    if constexpr (std::is_same_v<T, CreateLayer>)
                    {
                        step["op"] = "layer";
                        step["layer"] = QString::fromStdWString(edit.name);
                    }
                    else if constexpr (std::is_same_v<T, AddSolid>)
                    {
                        if (auto *box = std::get_if<Box>(&edit.shape))
                        {
                            create("box", edit.layer, {xy(box->corner), xy(bounds(edit.shape).maximum)});
                            step["z"] = box->corner.z;
                            step["sizes"] = QJsonArray{box->length, box->width, box->height};
                        }
                        else if (auto *c = std::get_if<Cylinder>(&edit.shape))
                        {
                            create("cylinder", edit.layer, {QJsonValue(xy(c->base))});
                            step["z"] = c->base.z;
                            step["sizes"] = QJsonArray{c->radius, c->height};
                        }
                        else
                        {
                            const auto &s = std::get<Sphere>(edit.shape);
                            create("sphere", edit.layer, {QJsonValue(xy(s.center))});
                            step["z"] = s.center.z;
                            step["sizes"] = QJsonArray{s.radius};
                        }
                    }
                    else if constexpr (std::is_same_v<T, ExtrudeProfile>)
                    {
                        create("extrude", edit.layer, {});
                        ref(edit.profile);
                        step["height"] = edit.height;
                    }
                    else if constexpr (std::is_same_v<T, CombineSolids>)
                    {
                        step["op"] = "combine";
                        step["target"] = symbol(edit.target);
                        step["tool"] = symbol(edit.tool);
                        step["kind"] = edit.kind == BooleanKind::Unite ? "UNION" : edit.kind == BooleanKind::Subtract ? "SUBTRACT" : "INTERSECT";
                    }
                    else if constexpr (std::is_same_v<T, AddLine>)
                        create("line", edit.layer, {xy(edit.line.start), xy(edit.line.end)});
                    else if constexpr (std::is_same_v<T, AddCircle>)
                    {
                        create("circle", edit.layer, {QJsonValue(xy(edit.circle.center))});
                        step["radius"] = edit.circle.radius;
                    }
                    else if constexpr (std::is_same_v<T, AddPolyline>)
                    {
                        QJsonArray points;
                        for (auto pt : edit.path.points)
                            points.append(xy(pt));
                        create("polyline", edit.layer, points);
                        step["closed"] = edit.path.closed;
                    }
                    else if constexpr (std::is_same_v<T, AddArc>)
                        create("arc", edit.layer, {xy(arcPoint(edit.arc, 0)), xy(arcPoint(edit.arc, 0.5)), xy(arcPoint(edit.arc, 1))});
                    else if constexpr (std::is_same_v<T, AddText> || std::is_same_v<T, SetText>)
                    {
                        if constexpr (std::is_same_v<T, AddText>)
                        {
                            create("text", edit.layer, {QJsonValue(xy(edit.text.position))});
                            step["text"] = QString::fromStdWString(edit.text.content);
                            step["height"] = edit.text.height;
                            step["rotation"] = edit.text.rotation * 180 / pi;
                        }
                        else
                        {
                            ref(edit.handle);
                            step["op"] = "set_text";
                            step["text"] = QString::fromStdWString(edit.content);
                            step["height"] = edit.height;
                            step["rotation"] = edit.rotation * 180 / pi;
                        }
                    }
                    else if constexpr (std::is_same_v<T, AddDimension>)
                    {
                        const auto &d = edit.dimension;
                        if (d.kind == DimensionKind::Radius || d.kind == DimensionKind::Diameter)
                        {
                            create(d.kind == DimensionKind::Radius ? "dim_radius" : "dim_diameter", edit.layer, {QJsonValue(xy(d.first))});
                            step["chord"] = QJsonArray{d.second.x - d.first.x, d.second.y - d.first.y};
                            step["leader"] = d.leader;
                        }
                        else
                        {
                            create(d.kind == DimensionKind::Aligned ? "dim_aligned" : "dim_linear", edit.layer,
                                   {xy(d.first), xy(d.second), xy(d.location)});
                            step["angle"] = d.rotation * 180 / pi;
                        }
                    }
                    else if constexpr (std::is_same_v<T, DefineBlock>)
                    {
                        step["op"] = "define_block";
                        step["name"] = QString::fromStdWString(edit.name);
                        step["base"] = xy(edit.base);
                        QJsonArray members;
                        for (auto id : edit.members)
                            members.append(symbol(id));
                        step["members"] = members;
                    }
                    else if constexpr (std::is_same_v<T, InsertBlock>)
                    {
                        create("insert", edit.layer, {QJsonValue(xy(edit.position))});
                        step["name"] = QString::fromStdWString(edit.name);
                        step["scale"] = edit.scale;
                        step["rotation"] = edit.rotation * 180 / pi;
                    }
                    else if constexpr (std::is_same_v<T, MirrorEntity>)
                    {
                        ref(edit.handle);
                        step["op"] = "mirror";
                        step["out"] = symbol(entry.result);
                        step["first"] = xy(edit.first);
                        step["second"] = xy(edit.second);
                    }
                    else if constexpr (std::is_same_v<T, ChangeLayer>)
                    {
                        ref(edit.handle);
                        step["op"] = "change";
                        step["layer"] = QString::fromStdWString(edit.layer);
                    }
                    else if constexpr (std::is_same_v<T, MoveEntity> || std::is_same_v<T, CopyEntity>)
                    {
                        ref(edit.handle);
                        step["op"] = "move";
                        step["delta"] = QJsonArray{edit.delta.x, edit.delta.y};
                        if (edit.delta.z != 0)
                            step["dz"] = edit.delta.z;
                        if constexpr (std::is_same_v<T, CopyEntity>)
                        {
                            step["op"] = "copy";
                            if (edit.degrees != 0)
                            {
                                step["op"] = "polar";
                                step["base"] = xy(edit.base);
                                step["angle"] = edit.degrees;
                            }
                            step["out"] = symbol(entry.result);
                        }
                    }
                    else if constexpr (std::is_same_v<T, ScaleSolid>)
                    {
                        ref(edit.handle);
                        step["op"] = "scale3d";
                        step["factors"] = QJsonArray{edit.factors.x, edit.factors.y, edit.factors.z};
                    }
                    else if constexpr (std::is_same_v<T, RotateSolid>)
                    {
                        ref(edit.handle);
                        step["op"] = "rotate3d";
                        step["first"] = QJsonArray{edit.first.x, edit.first.y, edit.first.z};
                        step["second"] = QJsonArray{edit.second.x, edit.second.y, edit.second.z};
                        step["angle"] = edit.degrees;
                    }
                    else if constexpr (std::is_same_v<T, RotateEntity>)
                    {
                        ref(edit.handle);
                        step["op"] = "rotate";
                        step["base"] = xy(edit.base);
                        step["angle"] = edit.degrees;
                    }
                    else if constexpr (std::is_same_v<T, SetGeometry>)
                    {
                        ref(edit.handle);
                        if (entry.field == GeometryField::Radius)
                        {
                            step["op"] = "radius";
                            step["radius"] = std::get<Circle>(edit.geometry).radius;
                        }
                        else if (entry.field == GeometryField::Center)
                        {
                            step["op"] = "center";
                            step["value"] = xy(std::get<Circle>(edit.geometry).center);
                        }
                        else if (entry.field)
                        {
                            const auto &line = std::get<Line>(edit.geometry);
                            const bool start = entry.field == GeometryField::Start;
                            step["op"] = start ? "start" : "end";
                            step["value"] = xy(start ? line.start : line.end);
                        }
                    }
                    else if constexpr (std::is_same_v<T, EraseEntity>)
                    {
                        ref(edit.handle);
                        step["op"] = "erase";
                    }
                },
                entry.operation);
            if (!step.contains("op"))
                throw std::invalid_argument(
                    QString("第 %1 项暂不支持反向生成。请撤销该步或重新录制，不能跳过可能影响后续对象的编辑。").arg(steps.size() + 1).toStdString());
            steps.append(step);
        }
    return steps;
}

/// 以 UTF-8 原子写入文本，失败时报告文件错误。
/// @param path 输出文件路径。
/// @param text 待写入的文本。
void saveUtf8(const QString &path, const QString &text)
{
    QSaveFile file(path);
    const auto bytes = text.toUtf8();
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
        throw std::runtime_error(("导出失败   " + file.errorString()).toStdString());
}
} // namespace

/// 从录制构造绘图模板并生成初始脚本预览。
/// @param scripts 调用脚本生成器的控制器。
/// @param recording 已经录制的操作序列。
DrawingTemplate::DrawingTemplate(ScriptController &scripts, const Recording &recording) : scripts_(scripts), steps_(describe(recording))
{
    configure({});
}

/// 向脚本生成器提交录制步骤和参数，读取生成结果。
/// @param values 用户提供的模板参数。
/// @param command 可选的插件命令名。
QJsonObject DrawingTemplate::generate(const QJsonObject &values, const QString &command) const
{
    const auto response = scripts_.manage("recording_source", json({{"steps", steps_}, {"values", values}, {"command", command}}));
    const auto result = QJsonDocument::fromJson(response.toUtf8()).object();
    if (result.value("source").toString().isEmpty())
        throw std::runtime_error("未生成有效的 Python 源码");
    return result;
}

/// 重新生成脚本预览并更新当前参数和验证状态。
/// @param values 本次要应用的参数值。
void DrawingTemplate::configure(const QJsonObject &values)
{
    auto result = generate(values, {});
    // 验证结果对应实际回放的源码。参数变动导致源码变化后，需要重新回放才能发布插件。
    if (result.value("source") != preview_.value("source"))
        validated_ = false;
    values_ = values;
    preview_ = std::move(result);
}

/// 在目标图纸上回放当前脚本，并标记回放验证成功。
/// @param canvas 目标画布。
/// @param order 显式的目标对象绑定顺序。
void DrawingTemplate::play(Canvas &canvas, const QJsonArray &order)
{
    if (canvas.session.recording() || canvas.session.busy())
        throw std::logic_error("请先停止录制并结束当前命令");
    QJsonObject request{{"source", source()}};
    if (!order.isEmpty())
        request["order"] = order;
    canvas.cancelPreview();
    validated_ = false;
    scripts_.execute(canvas, "recording_play", json(request));
    validated_ = true;
}

/// 把当前生成的 Python 脚本保存到文件。
/// @param path 目标 .py 路径。
void DrawingTemplate::saveScript(const QString &path) const
{
    if (QFileInfo(path).suffix().compare("py", Qt::CaseInsensitive) != 0)
        throw std::invalid_argument("请使用 .py 文件名");
    saveUtf8(path, source());
}

/// 把通过回放验证的模板发布为可加载插件。
/// @param folder 存放新插件目录的上级目录。
/// @param command 新插件命令名。
QString DrawingTemplate::publish(const QString &folder, const QString &command) const
{
    if (!validated_)
        throw std::logic_error("请用当前参数成功回放后再导出插件");
    const QString key = command.trimmed().toUpper();
    if (!QRegularExpression("^[A-Z][A-Z0-9_]{0,63}$").match(key).hasMatch())
        throw std::invalid_argument("命令名须以英文字母开头，限 64 个英文字母、数字或下划线");
    const auto plugin = generate(values_, key);
    const QDir parent(folder);
    const auto destination = parent.absoluteFilePath("recording_" + key);
    if (!parent.exists() || QFileInfo::exists(destination))
        throw std::invalid_argument("请选择现有目录，已存在的同名插件不会被覆盖");
    // 入口与清单一起发布。临时目录由 Qt 清理，遇到同名目录时绝不合并或覆盖。
    QTemporaryDir staging(parent.absoluteFilePath(".recording-XXXXXX"));
    if (!staging.isValid())
        throw std::runtime_error(staging.errorString().toStdString());
    saveUtf8(staging.filePath("main.py"), plugin.value("source").toString());
    const QJsonObject manifest{
        {"id", "agentcad.recorded." + key.toLower()}, {"name", "绘图录制 · " + key}, {"version", "1.0.0"}, {"entry", "main.py"}, {"api_version", 1}};
    saveUtf8(staging.filePath("plugin.json"), QString::fromUtf8(QJsonDocument(manifest).toJson()));
    if (!QDir().rename(staging.path(), destination))
        throw std::runtime_error("插件目录发布失败，请检查写入权限和同名目录");
    staging.setAutoRemove(false);
    return QDir(destination).filePath("plugin.json");
}
} // namespace agentcad
