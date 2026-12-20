#include <QRegularExpression>
#include <cmath>
#include <pythonoda/commands/session.h>
#include <stdexcept>

namespace pythonoda
{
namespace
{
double number(const QString &text)
{
    bool ok = false;
    const auto value = text.toDouble(&ok);
    if (!ok || !std::isfinite(value))
        throw std::invalid_argument("请输入有限数值");
    return value;
}

Point3d point(const QString &text)
{
    const auto values = text.split(',');
    if (values.size() != 2)
        throw std::invalid_argument("坐标格式为 x,y");
    return {number(values[0]), number(values[1])};
}
} // namespace

Session::Session(std::unique_ptr<oda::Drawing> drawing) : drawing_(std::move(drawing))
{
    if (!drawing_)
        throw std::invalid_argument("缺少文档");
    refresh();
}

void Session::refresh()
{
    model_ = drawing_->snapshot();
    if (!model_.layers.count(layer_))
        layer_ = model_.currentLayer;
    for (auto it = selection_.begin(); it != selection_.end();)
        if (!model_.entities.count(*it))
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
        else if (model_.entities.count(handle))
            selection_.insert(handle);
    }
}

std::vector<Handle> Session::apply(const std::vector<oda::Edit> &batch)
{
    if (batch.empty())
        return {};
    auto handles = drawing_->apply(batch);
    if (!running_)
        ++revision_;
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
        if (drawing_->atomic(body))
            ++revision_;
        running_ = false;
    }
    catch (...)
    {
        running_ = false;
        selection_ = savedSelection;
        layer_ = savedLayer;
        refresh();
        throw;
    }
}

void Session::saveCopy(const std::filesystem::path &path) const
{
    drawing_->saveCopy(path);
}

void Session::execute(const QString &command)
{
    const auto input = command.trimmed();
    const auto parts = input.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
    if (parts.isEmpty())
        return;
    const auto op = parts.front().toUpper();
    if (op == "LINE" && parts.size() == 3)
        apply({oda::AddLine{{point(parts[1]), point(parts[2])}, layer_}});
    else if (op == "CIRCLE" && parts.size() == 3)
        apply({oda::AddCircle{{point(parts[1]), number(parts[2])}, layer_}});
    else if (op == "LAYER" && parts.size() >= 2)
    {
        const auto name = input.mid(op.size()).trimmed().toStdWString();
        apply({oda::CreateLayer{name}});
        chooseLayer(name);
    }
    else if ((op == "MOVE" && parts.size() == 2) || (op == "ERASE" && parts.size() == 1))
    {
        if (selection_.empty())
            throw std::invalid_argument("请先选择实体");
        std::vector<oda::Edit> batch;
        if (op == "MOVE")
        {
            const auto delta = point(parts[1]);
            if (delta.x == 0 && delta.y == 0)
                return;
            for (auto id : selection_)
                batch.push_back(oda::MoveEntity{id, {delta.x, delta.y, 0}});
        }
        else
        {
            for (auto id : selection_)
                batch.push_back(oda::EraseEntity{id});
        }
        apply(batch);
    }
    else if (op == "CHPROP" && parts.size() >= 2)
    {
        const auto name = input.mid(op.size()).trimmed().toStdWString();
        if (selection_.empty())
            throw std::invalid_argument("请先选择要改层的实体");
        std::vector<oda::Edit> batch;
        for (auto handle : selection_)
            if (model_.entities.at(handle).layer != name)
                batch.push_back(oda::ChangeLayer{handle, name});
        apply(batch);
    }
    else if (op == "UNDO" && parts.size() == 1)
    {
        if (!revision_ || !drawing_->undo())
            throw std::logic_error("没有可撤销的操作");
        --revision_;
        refresh();
    }
    else if (op == "REDO" && parts.size() == 1)
    {
        if (!drawing_->redo())
            throw std::logic_error("没有可重做的操作");
        ++revision_;
        refresh();
    }
    else
        throw std::invalid_argument("命令或参数不正确。示例 LINE 0,0 120,0 或 CIRCLE 60,30 12");
}
} // namespace pythonoda
