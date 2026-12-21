#include <QRegularExpression>
#include <agentcad/commands/drafting.h>
#include <agentcad/commands/session.h>
#include <cmath>
#include <stdexcept>

namespace agentcad
{
Session::Session(std::unique_ptr<occt::Document> drawing, bool recovered) : document_(std::move(drawing))
{
    if (recovered)
        saved_.reset();
    if (!document_)
        throw std::invalid_argument("缺少文档");
    refresh();
}

void Session::refresh()
{
    model_ = document_->snapshot();
    if (!model_.layers.count(layer_))
        layer_ = model_.currentLayer;
    for (auto it = selection_.begin(); it != selection_.end();)
        if (!model_.visible(*it))
            it = selection_.erase(it);
        else
            ++it;
}

void Session::chooseLayer(const std::wstring &name)
{
    if (!model_.layers.count(name))
        throw std::invalid_argument("图层不存在");
    layer_ = name;
}

void Session::select(const std::vector<Handle> &handles, bool extend, bool remove)
{
    if (!extend && !remove)
        selection_.clear();
    for (auto handle : handles)
    {
        if (remove)
            selection_.erase(handle);
        else if (model_.visible(handle))
            selection_.insert(handle);
    }
}

void Session::startRecording()
{
    if (running_ || capture_)
        throw std::logic_error("已有命令或录制正在进行");
    capture_.emplace();
}

Recording Session::recordedCommands() const
{
    if (running_ || !capture_)
        throw std::logic_error("请在命令结束后读取当前录制");
    return {capture_->history.begin(), capture_->history.begin() + capture_->count};
}

Recording Session::stopRecording()
{
    if (running_ || !capture_)
        throw std::logic_error("请在命令结束后停止当前录制");
    auto state = std::move(*capture_);
    capture_.reset();
    state.history.resize(state.count);
    return std::move(state.history);
}

void Session::captureBatch(const std::vector<Edit> &batch, const std::vector<Handle> &results)
{
    // 在 refresh 前读取编辑前的类型与被修改字段，避免把另一图纸的圆心或端点覆盖成原图坐标。
    for (std::size_t index = 0; index < batch.size(); ++index)
    {
        RecordedEdit entry{batch[index], results.at(index), {}, {}};
        std::visit(
            [&](const auto &op)
            {
                using T = std::decay_t<decltype(op)>;
                if constexpr (std::is_same_v<T, ExtrudeProfile>)
                    entry.sourceType = model_.entities.at(op.profile).type();
                else if constexpr (std::is_same_v<T, ChangeLayer> || std::is_same_v<T, MoveEntity> || std::is_same_v<T, CopyEntity> ||
                                   std::is_same_v<T, MirrorEntity> || std::is_same_v<T, SetText> || std::is_same_v<T, RotateEntity> ||
                                   std::is_same_v<T, RotateSolid> || std::is_same_v<T, ScaleSolid> || std::is_same_v<T, EraseEntity> ||
                                   std::is_same_v<T, SetGeometry>)
                {
                    const auto found = model_.entities.find(op.handle);
                    if (found == model_.entities.end())
                        return;
                    const auto &entity = found->second;
                    const auto &geometry = entity.geometry;
                    entry.sourceType = entity.type();
                    if constexpr (std::is_same_v<T, SetGeometry>)
                    {
                        auto same = [](Point3d a, Point3d b) { return a.x == b.x && a.y == b.y && a.z == b.z; };
                        using Field = GeometryField;
                        if (const auto *shape = std::get_if<Circle>(&op.geometry))
                        {
                            const auto &original = std::get<Circle>(geometry);
                            if (same(original.center, shape->center))
                                entry.field = Field::Radius;
                            else if (original.radius == shape->radius)
                                entry.field = Field::Center;
                        }
                        else
                        {
                            const auto &line = std::get<Line>(op.geometry);
                            const auto &original = std::get<Line>(geometry);
                            if (same(original.start, line.start))
                                entry.field = Field::End;
                            else if (same(original.end, line.end))
                                entry.field = Field::Start;
                        }
                    }
                }
            },
            entry.operation);
        capture_->pending.push_back(std::move(entry));
    }
}

std::vector<Handle> Session::apply(const std::vector<Edit> &batch)
{
    if (batch.empty())
        return {};
    auto handles = document_->apply(batch);
    if (capture_)
        captureBatch(batch, handles);
    if (!running_)
        recordEdit();
    refresh();
    return handles;
}

void Session::runCommand(const std::function<void()> &body)
{
    if (running_)
        throw std::logic_error("Nested command dispatch is not allowed");
    const auto savedSelection = selection_;
    const auto savedLayer = layer_;
    running_ = true;
    try
    {
        if (document_->atomic(body))
            recordEdit();
        running_ = false;
    }
    catch (...)
    {
        running_ = false;
        if (capture_)
            capture_->pending.clear();
        selection_ = savedSelection;
        layer_ = savedLayer;
        refresh();
        throw;
    }
}

void Session::recordEdit()
{
    history_.resize(cursor_ + 1);
    history_.push_back(++latest_);
    ++cursor_;
    if (capture_)
    {
        // 脚本内多次 apply 同属一次提交。发生分支时同时截掉被放弃的重做记录。
        capture_->history.resize(capture_->count);
        capture_->history.push_back({revision(), std::move(capture_->pending)});
        capture_->pending.clear();
        ++capture_->count;
    }
}

void Session::saveAs(const std::filesystem::path &path)
{
    document_->saveAs(path);
    saved_ = revision();
}

std::filesystem::path Session::save()
{
    if (running_ || !document_->hasWorkingFile())
        throw std::logic_error("请结束命令并另存为新的工作图");
    if (!modified())
        return {};
    auto backup = document_->save();
    saved_ = revision();
    return backup;
}

void Session::saveCopy(const std::filesystem::path &path) const
{
    document_->saveCopy(path);
}

void Session::exportStep(const std::filesystem::path &path) const
{
    document_->exportStep(path);
}

std::size_t Session::setGeometry(const std::vector<Handle> &ids, GeometryField field, const FieldValue &value)
{
    using Field = GeometryField;
    std::vector<Edit> batch;
    auto replacePoint = [&](Point3d &old)
    {
        const auto p = std::get<Point3d>(value);
        const bool changed = p.x != old.x || p.y != old.y || p.z != old.z;
        old = p;
        return changed;
    };
    // 整组选集先解析再提交。跳过完全相同的值，不消耗撤销步，也不丢掉可重做的分支。
    for (const auto id : std::set<Handle>(ids.begin(), ids.end()))
    {
        const auto &geometry = model_.entities.at(id).geometry;
        if (field == Field::Start || field == Field::End)
        {
            if (!std::holds_alternative<Line>(geometry))
                throw std::invalid_argument("起点、终点只能修改直线");
            auto line = std::get<Line>(geometry);
            if (replacePoint(field == Field::Start ? line.start : line.end))
                batch.push_back(SetGeometry{id, line});
        }
        else
        {
            if (!std::holds_alternative<Circle>(geometry))
                throw std::invalid_argument("圆心、半径只能修改圆");
            auto circle = std::get<Circle>(geometry);
            if (field == Field::Center)
            {
                if (!replacePoint(circle.center))
                    continue;
            }
            else
            {
                const auto r = std::get<double>(value);
                if (circle.radius == r)
                    continue;
                circle.radius = r;
            }
            batch.push_back(SetGeometry{id, circle});
        }
    }
    return apply(batch).size();
}

void Session::editSolid(Handle id, Point3d center, Vector3d size)
{
    const auto *body = std::get_if<SolidInfo>(&model_.entities.at(id).geometry);
    if (!body || !body->extents)
        throw std::invalid_argument("请先选择一个具有有效范围的三维实体");
    const auto origin = body->extents->center();
    const auto old = body->extents->size();
    const Vector3d move{center.x - origin.x, center.y - origin.y, center.z - origin.z};
    validateDisplacement(move);
    std::vector<Edit> edits;
    if (size.x != old.x || size.y != old.y || size.z != old.z)
    {
        const Vector3d factors{size.x / old.x, size.y / old.y, size.z / old.z};
        validateScale(factors);
        edits.push_back(ScaleSolid{id, factors});
    }
    if (move.x != 0 || move.y != 0 || move.z != 0)
        edits.push_back(MoveEntity{id, move});
    // 缩放与定位共同构成一次属性修改，任一步失败均保留原拓扑和原位置。
    apply(edits);
}

void Session::execute(const QString &command)
{
    const auto input = command.trimmed();
    const auto parts = input.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
    if (parts.isEmpty())
        return;
    const auto op = parts.front().toUpper();
    if (auto solid = input::modeling(parts, selection_, layer_))
    {
        const auto ids = apply({*solid});
        select(ids, false, false);
    }
    else if (op == "LINE" && parts.size() == 3)
        apply({AddLine{{input::point(parts[1]), input::point(parts[2])}, layer_}});
    else if (op == "CIRCLE" && parts.size() == 3)
        apply({AddCircle{{input::point(parts[1]), input::number(parts[2])}, layer_}});
    else if ((op == "PLINE" || op == "POLYLINE") && parts.size() >= 3)
    {
        Polyline path;
        const auto last = parts.last().toUpper();
        path.closed = last == "C" || last == "CLOSE";
        for (int i = 1; i < parts.size() - int(path.closed); ++i)
            path.points.push_back(input::point(parts[i]));
        apply({AddPolyline{std::move(path), layer_}});
    }
    else if ((op == "RECTANG" || op == "RECTANGLE" || op == "RECT") && parts.size() == 3)
        apply({AddPolyline{rectangle(input::point(parts[1]), input::point(parts[2])), layer_}});
    else if (op == "ARC" && parts.size() == 4)
        apply({AddArc{threePointArc(input::point(parts[1]), input::point(parts[2]), input::point(parts[3])), layer_}});
    else if (op == "TEXT" && parts.size() >= 5)
    {
        // 正文保留内部空格，避免工程编号或列对齐被简化。
        const auto content = input.section(QRegularExpression("\\s+"), 4).toStdWString();
        apply({AddText{{input::point(parts[1]), content, input::number(parts[2]), input::number(parts[3]) * (pi / 180)}, layer_}});
    }
    else if (op == "TEXTEDIT" && parts.size() >= 4)
    {
        if (selection_.size() != 1)
            throw std::invalid_argument("请先选一条单行文字");
        apply({SetText{*selection_.begin(), input.section(QRegularExpression("\\s+"), 3).toStdWString(), input::number(parts[1]),
                       input::number(parts[2]) * (pi / 180)}});
    }
    else if ((op == "DIMALIGNED" || op == "DIMLINEAR" || op == "DIMVERTICAL") && parts.size() == 4)
    {
        Dimension d{op == "DIMALIGNED" ? DimensionKind::Aligned : DimensionKind::Linear, input::point(parts[1]), input::point(parts[2]),
                    input::point(parts[3])};
        if (op == "DIMVERTICAL")
            d.rotation = pi / 2;
        apply({AddDimension{d, layer_}});
    }
    else if ((op == "DIMRADIUS" || op == "DIMDIAMETER") && (parts.size() == 3 || parts.size() == 4))
    {
        Dimension d{op == "DIMRADIUS" ? DimensionKind::Radius : DimensionKind::Diameter, input::point(parts[1]), input::point(parts[2]), {}};
        if (parts.size() == 4)
            d.leader = input::number(parts[3]);
        apply({AddDimension{d, layer_}});
    }
    else if (op == "BLOCK" && parts.size() == 3)
        apply({DefineBlock{parts[1].toStdWString(), input::point(parts[2]), {selection_.begin(), selection_.end()}}});
    else if (op == "INSERT" && parts.size() >= 3 && parts.size() <= 5)
        apply({InsertBlock{parts[1].toStdWString(), input::point(parts[2]), parts.size() >= 4 ? input::number(parts[3]) : 1,
                           parts.size() == 5 ? input::number(parts[4]) * (pi / 180) : 0, layer_}});
    else if (op == "RENAMEBLOCK" && parts.size() == 3)
        apply({RenameBlock{parts[1].toStdWString(), parts[2].toStdWString()}});
    else if (op == "DELETEBLOCK" && parts.size() == 2)
        apply({DeleteBlock{parts[1].toStdWString()}});
    else if (op == "MIRROR" && parts.size() == 3)
        apply(drafting::mirror({selection_.begin(), selection_.end()}, input::point(parts[1]), input::point(parts[2])));
    else if ((op == "ARRAY" || op == "ARRAYRECT") && parts.size() == 5)
        apply(drafting::rectangular({selection_.begin(), selection_.end()}, parts[1].toInt(), parts[2].toInt(), input::number(parts[3]),
                                    input::number(parts[4])));
    else if (op == "ARRAYPOLAR" && (parts.size() == 3 || parts.size() == 4))
        apply(drafting::polar({selection_.begin(), selection_.end()}, input::point(parts[1]), parts[2].toInt(),
                              parts.size() == 4 ? input::number(parts[3]) : 360));
    else if (op == "EXTEND" && parts.size() == 3)
        apply(drafting::extend(model_, parts[1].toULongLong(nullptr, 16), {selection_.begin(), selection_.end()}, input::point(parts[2])));
    else if (op == "FILLET" && parts.size() == 6)
        apply(drafting::fillet(model_, parts[2].toULongLong(nullptr, 16), input::point(parts[3]), parts[4].toULongLong(nullptr, 16),
                               input::point(parts[5]), input::number(parts[1])));
    else if (op == "OFFSET" && (parts.size() == 2 || parts.size() == 3))
    {
        if (selection_.size() != 1)
            throw std::invalid_argument("请先选中一条偏移曲线");
        OffsetEntity offset{*selection_.begin(), input::number(parts[1]), {}};
        if (parts.size() == 3)
            offset.side = input::point(parts[2]);
        apply({offset});
    }
    else if (op == "TRIM" && parts.size() == 3)
    {
        bool ok = false;
        const auto target = parts[1].toULongLong(&ok, 16);
        if (!ok || selection_.empty())
            throw std::invalid_argument("先选修剪边界，再输入 TRIM 对象十六进制句柄 拾取点");
        apply({TrimEntity{target, {selection_.begin(), selection_.end()}, input::point(parts[2])}});
    }
    else if (op == "LAYER" && parts.size() >= 2)
    {
        const auto name = input.mid(op.size()).trimmed().toStdWString();
        apply({CreateLayer{name}});
        chooseLayer(name);
    }
    else if ((op == "LAYLOCK" || op == "LAYUNLOCK" || op == "LAYOFF" || op == "LAYON") && parts.size() >= 2)
    {
        const auto name = input.mid(op.size()).trimmed();
        const bool lock = op == "LAYLOCK" || op == "LAYUNLOCK";
        const bool value = op == "LAYLOCK" || op == "LAYOFF";
        for (const auto &[key, flags] : model_.layers)
        {
            if (QString::fromStdWString(key).compare(name, Qt::CaseInsensitive) != 0)
                continue;
            if ((lock ? flags.locked : flags.off) != value)
                apply({SetLayerFlag{key, lock ? LayerFlag::Locked : LayerFlag::Off, value}});
            return;
        }
        throw std::invalid_argument("图层不存在");
    }
    else if (((op == "MOVE" || op == "COPY") && parts.size() == 2) || (op == "ROTATE" && parts.size() == 3) || (op == "ERASE" && parts.size() == 1))
    {
        if (selection_.empty())
            throw std::invalid_argument("请先选择实体");
        std::vector<Edit> batch;
        if (op == "ROTATE")
        {
            const auto base = input::point(parts[1]);
            const auto degrees = input::number(parts[2]);
            if (std::remainder(degrees, 360.0) == 0)
                return;
            for (auto id : selection_)
                batch.push_back(RotateEntity{id, base, degrees});
        }
        else if (op == "MOVE" || op == "COPY")
        {
            const auto delta = input::spatialPoint(parts[1]);
            if (delta.x == 0 && delta.y == 0 && delta.z == 0)
                return;
            for (auto id : selection_)
                if (op == "COPY")
                    batch.push_back(CopyEntity{id, {delta.x, delta.y, delta.z}});
                else
                    batch.push_back(MoveEntity{id, {delta.x, delta.y, delta.z}});
        }
        else
        {
            for (auto id : selection_)
                batch.push_back(EraseEntity{id});
        }
        apply(batch);
    }
    else if ((op == "STARTPOINT" || op == "ENDPOINT" || op == "CENTER" || op == "RADIUS") && parts.size() == 2)
    {
        if (selection_.empty() || (op != "RADIUS" && selection_.size() != 1))
            throw std::invalid_argument("请选中一个图元。批量修改半径时可同时选择多个圆");
        using Field = GeometryField;
        const std::vector<Handle> ids(selection_.begin(), selection_.end());
        if (op == "RADIUS")
            setGeometry(ids, Field::Radius, input::number(parts[1]));
        else
            setGeometry(ids, op == "STARTPOINT" ? Field::Start : op == "ENDPOINT" ? Field::End : Field::Center, input::point(parts[1]));
    }
    else if (op == "CHPROP" && parts.size() >= 2)
    {
        const auto name = input.mid(op.size()).trimmed().toStdWString();
        if (selection_.empty())
            throw std::invalid_argument("请先选择要改层的实体");
        std::vector<Edit> batch;
        for (auto handle : selection_)
            if (model_.entities.at(handle).layer != name)
                batch.push_back(ChangeLayer{handle, name});
        apply(batch);
    }
    else if (op == "UNDO" && parts.size() == 1)
    {
        if (!canUndo() || !document_->undo())
            throw std::logic_error("没有可撤销的操作");
        if (capture_ && capture_->count && capture_->history[capture_->count - 1].revision == revision())
            --capture_->count;
        --cursor_;
        refresh();
    }
    else if (op == "REDO" && parts.size() == 1)
    {
        if (!canRedo() || !document_->redo())
            throw std::logic_error("没有可重做的操作");
        ++cursor_;
        if (capture_ && capture_->count < capture_->history.size() && capture_->history[capture_->count].revision == revision())
            ++capture_->count;
        refresh();
    }
    else
        throw std::invalid_argument("命令或参数不正确。示例 LINE 0,0 120,0 或 CIRCLE 60,30 12");
}
} // namespace agentcad
