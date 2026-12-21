#include "model.h"
#include <agentcad/storage/publish_copy.h>
#include <QFileInfo>
#include <cmath>

namespace agentcad::occt
{
namespace
{
using storage::FileFormat;

bool isStep(const QString &path)
{
    const auto extension = QFileInfo(path).suffix().toLower();
    return extension == "step" || extension == "stp";
}

bool sameDefinitions(const Model &expected, const Model &actual)
{
    // 模型空间快照只有块名称、基点和引用数。单独核对块内成员，防止重开后插入空块或错位的图元。
    if (expected.definitions.size() != actual.definitions.size())
        return false;
    for (const auto &[id, members] : expected.definitions)
    {
        const auto found = actual.definitions.find(id);
        if (found == actual.definitions.end() || members.size() != found->second.size())
            return false;
        ModelSnapshot before, after;
        for (size_t i = 0; i < members.size(); ++i)
        {
            before.entities.emplace(i, members[i]);
            after.entities.emplace(i, found->second[i]);
        }
        if (!firstDifference(before, after).empty())
            return false;
    }
    return true;
}

double totalVolume(const Model &model)
{
    double v = 0;
    for (const auto &[id, shape] : model.shapes)
        v += *std::get<SolidInfo>(model.data.entities.at(id).geometry).volume;
    return v;
}
} // namespace

struct Document::State
{
    std::shared_ptr<Scene> scene = std::make_shared<Scene>();
    std::vector<std::shared_ptr<const Model>> past, future;
    // 一次命令最多分离一次拓扑与元数据。脚本能立即读到刚写入的几何，视口仅在提交后切换版本。
    std::shared_ptr<Model> pending;
    bool grouping = false, rejected = false;
    // 已发出的句柄永久占用，回滚与撤销均不能让旧 Python 代理指向其他对象。
    Handle next = 2;
    std::unique_ptr<storage::DrawingSource> source;
    QString workingPath;
    storage::DrawingFingerprint baseline{};

    const Model &current() const
    {
        scene->check();
        return pending ? *pending : *scene->model;
    }

    void idle() const
    {
        scene->check();
        if (grouping)
            throw std::logic_error("请先完成当前命令");
    }
};

Document::Document() : state_(std::make_unique<State>())
{
}

Document::~Document() = default;

std::shared_ptr<const Scene> Document::scene() const
{
    state_->scene->check();
    return state_->scene;
}

std::unique_ptr<Document> Document::open(const std::filesystem::path &path)
{
    auto drawing = std::make_unique<Document>();
    auto &state = *drawing->state_;
    const auto file = QString::fromStdWString(path.native());
    const bool step = isStep(file);
    // 连续保存留下的 .bak 仍须通过工程签名、摘要和模型校验。打开后只允许另存。
    if (!step && !file.endsWith(".agcad", Qt::CaseInsensitive) && !file.endsWith(".bak", Qt::CaseInsensitive))
        throw std::invalid_argument("请选择 .agcad 工程、.bak 工程备份或 .step / .stp 实体文件");
    auto input = storage::DrawingSource::open(file, step ? FileFormat::Step : FileFormat::Project);
    if (auto error = std::get_if<storage::SourceFailure>(&input))
        throw std::runtime_error("无法打开文件，请检查格式、文件路径和占用情况 (Windows " + std::to_string(error->nativeError) + ")");
    state.source = std::move(std::get<0>(input));
    auto model = invoke([&] { return step ? readStep(state.source->path(), state.next) : readProject(state.source->path(), state.next); });
    state.scene->model = std::make_shared<Model>(std::move(model));
    return drawing;
}

std::unique_ptr<Document> Document::recover(const std::filesystem::path &snapshot)
{
    auto drawing = open(snapshot);
    drawing->state_->source.reset();
    return drawing;
}

ModelSnapshot Document::snapshot() const
{
    return state_->current().data;
}

bool Document::interferes(Handle a, Handle b) const
{
    const auto &model = state_->current();
    if (a == b)
        throw std::invalid_argument("请指定两个不同的实体");
    return invoke([&] { return overlap(model.solid(a, false), model.solid(b, false)); });
}

std::vector<EntityInfo> Document::previewCurve(const Edit &change) const
{
    return invoke([&] { return state_->current().curves(change); });
}

bool Document::atomic(const std::function<void()> &body)
{
    auto &s = *state_;
    s.idle();
    s.grouping = true;
    s.rejected = false;
    try
    {
        body();
        if (s.rejected)
            throw std::runtime_error("命令中存在失败的操作，已回滚");
        const bool edited = bool(s.pending);
        if (edited)
        {
            s.past.push_back(s.scene->model);
            s.future.clear();
            s.scene->model = std::move(s.pending);
        }
        s.grouping = false;
        return edited;
    }
    catch (...)
    {
        s.pending.reset();
        s.grouping = false;
        throw;
    }
}

std::vector<Handle> Document::apply(const std::vector<Edit> &changes)
{
    auto &s = *state_;
    s.scene->check();
    if (changes.empty())
        return {};
    if (!s.grouping)
    {
        std::vector<Handle> ids;
        atomic([&] { ids = apply(changes); });
        return ids;
    }
    if (s.rejected)
        throw std::logic_error("命令已中止");
    try
    {
        if (!s.pending)
            s.pending = std::make_shared<Model>(*s.scene->model);
        return invoke([&] { return s.pending->edit(changes, s.next); });
    }
    catch (...)
    {
        s.rejected = true;
        throw;
    }
}

bool Document::undo()
{
    auto &s = *state_;
    s.idle();
    if (s.past.empty())
        return false;
    s.future.push_back(s.scene->model);
    s.scene->model = s.past.back();
    s.past.pop_back();
    return true;
}

bool Document::redo()
{
    auto &s = *state_;
    s.idle();
    if (s.future.empty())
        return false;
    s.past.push_back(s.scene->model);
    s.scene->model = s.future.back();
    s.future.pop_back();
    return true;
}

std::filesystem::path Document::path() const
{
    state_->scene->check();
    return (state_->source ? state_->source->path() : state_->workingPath).toStdWString();
}

bool Document::hasWorkingFile() const
{
    state_->scene->check();
    return !state_->workingPath.isEmpty();
}

void Document::saveAs(const std::filesystem::path &file)
{
    publish(file, Output::SaveAs);
}

void Document::saveCopy(const std::filesystem::path &file) const
{
    publish(file, Output::Copy);
}

std::filesystem::path Document::save()
{
    if (!hasWorkingFile())
        throw std::logic_error("请先另存为新工程");
    return publish(path(), Output::Save);
}

std::filesystem::path Document::publish(const std::filesystem::path &file, Output mode) const
{
    auto &s = *state_;
    s.idle();
    const auto dest = QFileInfo(QString::fromStdWString(file.native())).absoluteFilePath();
    const bool step = isStep(dest);
    if (step && mode != Output::Copy)
        throw std::invalid_argument("STEP 只交换实体，请保存 .agcad 工程或使用导出 STEP");
    auto write = [&](const QString &temp)
    {
        invoke(
            [&]
            {
                if (step)
                    occt::writeStep(temp, *s.scene->model);
                else
                    occt::writeProject(temp, *s.scene->model, s.next);
            });
    };
    auto verify = [&](const QString &temp)
    {
        invoke(
            [&]
            {
                Handle next = 2;
                if (step)
                {
                    auto reopened = occt::readStep(temp, next);
                    const double expected = totalVolume(*s.scene->model);
                    if (std::abs(totalVolume(reopened) - expected) > expected * 1e-5)
                        throw std::runtime_error("STEP 重开后实体总体积不符");
                    return;
                }
                auto reopened = occt::readProject(temp, next);
                if (s.next != next || reopened.layerIds != s.scene->model->layerIds || !firstDifference(s.scene->model->data, reopened.data).empty() ||
                    !sameDefinitions(*s.scene->model, reopened))
                    throw std::runtime_error("工程重开校验失败，取消保存");
            });
    };
    if (mode == Output::Copy)
    {
        storage::publishNewDrawing(dest, write, verify, step ? FileFormat::Step : FileFormat::Project);
        return {};
    }
    auto published = storage::publishWorkingDrawing(dest, write, verify, mode == Output::Save ? &s.baseline : nullptr, FileFormat::Project);
    s.workingPath = dest;
    s.baseline = std::move(published.baseline);
    s.source.reset();
    return published.backup.toStdWString();
}
} // namespace agentcad::occt
