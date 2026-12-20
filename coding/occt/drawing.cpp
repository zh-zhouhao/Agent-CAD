#include "model.h"
#include <QFileInfo>
#include <cmath>

namespace pythonoda::oda
{
namespace
{
using storage::FileFormat;

bool isStep(const QString &path)
{
    const auto extension = QFileInfo(path).suffix().toLower();
    return extension == "step" || extension == "stp";
}

bool sameDefinitions(const occt::Model &expected, const occt::Model &actual)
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

double totalVolume(const occt::Model &model)
{
    double v = 0;
    for (const auto &[id, shape] : model.shapes)
        v += *std::get<SolidInfo>(model.data.entities.at(id).geometry).volume;
    return v;
}
} // namespace

Runtime::Runtime() : state_(std::make_shared<detail::RuntimeState>())
{
}

Runtime::~Runtime() = default;

Drawing::Drawing(std::unique_ptr<Impl> impl) : impl_(std::move(impl))
{
}

Drawing::~Drawing() = default;

std::unique_ptr<Drawing> Drawing::create(Runtime &runtime)
{
    runtime.state_->check();
    auto impl = std::make_unique<Impl>();
    impl->runtime = runtime.state_;
    return std::unique_ptr<Drawing>(new Drawing(std::move(impl)));
}

std::unique_ptr<Drawing> Drawing::open(Runtime &runtime, const std::filesystem::path &path)
{
    auto drawing = create(runtime);
    auto &state = *drawing->impl_;
    const auto file = QString::fromStdWString(path.native());
    if (file.endsWith(".dwg", Qt::CaseInsensitive))
        throw std::runtime_error("请使用已授权的 ODA 兼容版打开 DWG，OCCT 版支持 .agcad 和 STEP 实体");
    const bool step = isStep(file);
    auto input = storage::DrawingSource::open(file, step ? FileFormat::Step : FileFormat::Project);
    if (auto error = std::get_if<storage::SourceFailure>(&input))
        throw std::runtime_error("无法打开文件，请检查格式、文件路径和占用情况 (Windows " + std::to_string(error->nativeError) + ")");
    state.source = std::move(std::get<0>(input));
    *state.model =
        occt::invoke([&] { return step ? occt::readStep(state.source->path(), state.next) : occt::readProject(state.source->path(), state.next); });
    return drawing;
}

std::unique_ptr<Drawing> Drawing::recover(Runtime &runtime, const std::filesystem::path &snapshot)
{
    auto drawing = open(runtime, snapshot);
    drawing->impl_->source.reset();
    return drawing;
}

ModelSnapshot Drawing::snapshot() const
{
    impl_->check();
    return impl_->model->data;
}

bool Drawing::interferes(Handle a, Handle b) const
{
    impl_->check();
    if (a == b)
        throw std::invalid_argument("请指定两个不同的实体");
    return occt::invoke([&] { return occt::overlap(impl_->model->solid(a, false), impl_->model->solid(b, false)); });
}

std::vector<EntityInfo> Drawing::previewCurve(const Edit &change) const
{
    impl_->check();
    return occt::invoke([&] { return impl_->model->curves(change); });
}

bool Drawing::atomic(const std::function<void()> &body)
{
    auto &s = *impl_;
    s.idle();
    auto before = s.model;
    s.grouping = true;
    s.rejected = s.dirty = false;
    try
    {
        body();
        if (s.rejected)
            throw std::runtime_error("命令中存在失败的操作，已回滚");
        if (s.dirty)
        {
            s.past.push_back(before);
            s.future.clear();
        }
        s.grouping = false;
        return s.dirty;
    }
    catch (...)
    {
        s.model = std::move(before);
        s.grouping = false;
        throw;
    }
}

std::vector<Handle> Drawing::apply(const std::vector<Edit> &changes)
{
    auto &s = *impl_;
    s.check();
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
        // 一个 Python 事务只有第一次实际写入需要分离版本，后续 API 立即看到前面的结果。
        if (!s.dirty)
        {
            s.model = std::make_shared<occt::Model>(*s.model);
            s.dirty = true;
        }
        return occt::invoke([&] { return s.model->edit(changes, s.next); });
    }
    catch (...)
    {
        s.rejected = true;
        throw;
    }
}

bool Drawing::undo()
{
    auto &s = *impl_;
    s.idle();
    if (s.past.empty())
        return false;
    s.future.push_back(s.model);
    s.model = s.past.back();
    s.past.pop_back();
    return true;
}

bool Drawing::redo()
{
    auto &s = *impl_;
    s.idle();
    if (s.future.empty())
        return false;
    s.past.push_back(s.model);
    s.model = s.future.back();
    s.future.pop_back();
    return true;
}

std::filesystem::path Drawing::path() const
{
    impl_->check();
    return (impl_->source ? impl_->source->path() : impl_->workingPath).toStdWString();
}

bool Drawing::hasWorkingFile() const
{
    impl_->check();
    return !impl_->workingPath.isEmpty();
}

void Drawing::saveAs(const std::filesystem::path &file)
{
    publish(file, Output::SaveAs);
}

void Drawing::saveCopy(const std::filesystem::path &file) const
{
    publish(file, Output::Copy);
}

std::filesystem::path Drawing::save()
{
    if (!hasWorkingFile())
        throw std::logic_error("请先另存为新工程");
    return publish(path(), Output::Save);
}

std::filesystem::path Drawing::publish(const std::filesystem::path &file, Output mode) const
{
    auto &s = *impl_;
    s.idle();
    const auto dest = QFileInfo(QString::fromStdWString(file.native())).absoluteFilePath();
    const bool step = isStep(dest);
    if (step && mode != Output::Copy)
        throw std::invalid_argument("STEP 只交换实体，请保存 .agcad 工程或使用导出 STEP");
    auto write = [&](const QString &temp)
    {
        occt::invoke(
            [&]
            {
                if (step)
                    occt::writeStep(temp, *s.model);
                else
                    occt::writeProject(temp, *s.model, s.next);
            });
    };
    auto verify = [&](const QString &temp)
    {
        occt::invoke(
            [&]
            {
                Handle next = 2;
                if (step)
                {
                    auto reopened = occt::readStep(temp, next);
                    const double expected = totalVolume(*s.model);
                    if (std::abs(totalVolume(reopened) - expected) > expected * 1e-5)
                        throw std::runtime_error("STEP 重开后实体总体积不符");
                    return;
                }
                auto reopened = occt::readProject(temp, next);
                if (s.next != next || reopened.layerIds != s.model->layerIds || !firstDifference(s.model->data, reopened.data).empty() ||
                    !sameDefinitions(*s.model, reopened))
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
} // namespace pythonoda::oda
