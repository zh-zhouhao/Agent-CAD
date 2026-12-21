#include "model.h"
#include <agentcad/storage/publish_copy.h>
#include <QFileInfo>
#include <cmath>

namespace agentcad::occt
{
namespace
{
using storage::FileFormat;

/// 根据文件名判断是否使用 STEP 读取流程。
/// @param path 待判断的图纸路径。
bool isStep(const QString &path)
{
    const auto extension = QFileInfo(path).suffix().toLower();
    return extension == "step" || extension == "stp";
}

/// 逐个比较原工程与重开工程的块定义成员。
/// @param expected 预期工程模型。
/// @param actual 重开得到的模型。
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

/// 累加工程中所有实体的可用体积。
/// @param model 待统计模型。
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

    /// 返回当前文档模型，事务中优先读取暂存编辑版本。
    const Model &current() const
    {
        scene->check();
        return pending ? *pending : *scene->model;
    }

    /// 确认调用位于文档所属线程且没有正在进行的写事务。
    void idle() const
    {
        scene->check();
        if (grouping)
            throw std::logic_error("请先完成当前命令");
    }
};

/// 创建独立的空白工程及其场景和历史。
Document::Document() : state_(std::make_unique<State>())
{
}

/// 销毁工程状态并释放文件来源对象。
Document::~Document() = default;

/// 提供视口共享的已提交场景。
std::shared_ptr<const Scene> Document::scene() const
{
    state_->scene->check();
    return state_->scene;
}

/// 以外部来源身份打开工程、备份或 STEP 图纸。
/// @param path 要打开的路径。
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
    // 在 OCCT 调用入口按图纸格式加载模型。
    auto model = invoke([&] { return step ? readStep(state.source->path(), state.next) : readProject(state.source->path(), state.next); });
    state.scene->model = std::make_shared<Model>(std::move(model));
    return drawing;
}

/// 从快照创建恢复文档，后续保存时另选工作路径。
/// @param snapshot 要读取的恢复快照路径。
std::unique_ptr<Document> Document::recover(const std::filesystem::path &snapshot)
{
    auto drawing = open(snapshot);
    drawing->state_->source.reset();
    return drawing;
}

/// 返回当前模型的值快照，事务内也可读取暂存编辑。
ModelSnapshot Document::snapshot() const
{
    return state_->current().data;
}

/// 检查两个实体是否存在正体积的重叠。
/// @param a 第一实体句柄。
/// @param b 第二实体句柄。
bool Document::interferes(Handle a, Handle b) const
{
    const auto &model = state_->current();
    if (a == b)
        throw std::invalid_argument("请指定两个不同的实体");
    // 从当前模型取得两个内核实体并检查重叠。
    return invoke([&] { return overlap(model.solid(a, false), model.solid(b, false)); });
}

SolidInspection Document::inspectSolid(Handle id) const
{
    const auto &model = state_->current();
    return invoke([&] { return inspect(model.solid(id, false)); });
}

Clearance Document::clearance(Handle first, Handle second) const
{
    const auto &model = state_->current();
    if (first == second)
        throw std::invalid_argument("测量间距需要两个不同的实体");
    return invoke([&] { return minimumClearance(model.solid(first, false), model.solid(second, false)); });
}

/// 计算偏移或修剪的预览几何。
/// @param change 待预览的曲线操作。
std::vector<EntityInfo> Document::previewCurve(const Edit &change) const
{
    // 从当前模型计算曲线预览结果。
    return invoke([&] { return state_->current().curves(change); });
}

/// 执行原子命令，在成功时一次发布模型并登记撤销记录。
/// @param body 事务范围内执行的回调。
bool Document::atomic(const std::function<void()> &body)
{
    auto &s = *state_;
    s.idle();
    s.grouping = true;
    s.rejected = false;
    try
    {
        body();
        // 脚本即使捕获了单次写入的异常，前面成功的编辑也不能留在图纸里。
        if (s.rejected)
            throw std::runtime_error("命令中存在失败的操作，已回滚");
        const bool edited = bool(s.pending);
        if (edited)
        {
            s.past.push_back(s.scene->model);
            s.future.clear();
            // 完整提交后一次更新共享场景，所有视口随后读取同一个新版本。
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

/// 按顺序应用编辑批次，并返回内核给出的结果句柄。
/// @param changes 待执行的编辑请求。
std::vector<Handle> Document::apply(const std::vector<Edit> &changes)
{
    auto &s = *state_;
    s.scene->check();
    if (changes.empty())
        return {};
    // 独立批次也走同一个事务入口，和复合命令共用提交及回滚逻辑。
    if (!s.grouping)
    {
        std::vector<Handle> ids;
        // 为独立批次创建事务后复用同一个编辑入口。
        atomic([&] { ids = apply(changes); });
        return ids;
    }
    if (s.rejected)
        throw std::logic_error("命令已中止");
    try
    {
        if (!s.pending)
            s.pending = std::make_shared<Model>(*s.scene->model);
        // 先写入事务的暂存模型，内核异常统一转换后交给事务判定是否回滚。
        // 在暂存模型上应用编辑，并推进全局对象编号。
        return invoke([&] { return s.pending->edit(changes, s.next); });
    }
    catch (...)
    {
        s.rejected = true;
        throw;
    }
}

/// 恢复上一份已提交模型，并保存当前版本供重做。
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

/// 还原最近撤销的提交。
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

/// 返回当前工作路径，未另存时返回外部来源路径。
std::filesystem::path Document::path() const
{
    state_->scene->check();
    return (state_->source ? state_->source->path() : state_->workingPath).toStdWString();
}

/// 判断工程是否已经绑定可继续保存的工作图。
bool Document::hasWorkingFile() const
{
    state_->scene->check();
    return !state_->workingPath.isEmpty();
}

/// 发布新工作图并记录保存基线。
/// @param file 另存为的工作图路径。
void Document::saveAs(const std::filesystem::path &file)
{
    publish(file, Output::SaveAs);
}

/// 发布可独立重开的工程副本。
/// @param file 新副本路径。
void Document::saveCopy(const std::filesystem::path &file) const
{
    publish(file, Output::Copy);
}

/// 导出并验证工程中的封闭三维实体。
/// @param file 新 STEP 文件路径。
void Document::exportStep(const std::filesystem::path &file) const
{
    state_->idle();
    const auto dest = QString::fromStdWString(file.native());
    if (!isStep(dest))
        throw std::invalid_argument("导出实体请选择 .step 或 .stp 文件名");
    const auto &model = *state_->scene->model;
    // 通过 OCCT 内核入口把当前模型写到 STEP 暂存文件。
    // 参数 temp 为STEP 暂存路径。
    auto write = [&](const QString &temp) { invoke([&] { writeStep(temp, model); }); };
    // 重开暂存 STEP 并比较往返前后的实体总体积。
    // 参数 temp 为待验证的 STEP 暂存路径。
    auto verify = [&](const QString &temp)
    {
        // 装配和复合体可展开为多个实体，不能用工程对象数代替交换后的实体数。
        Handle next = 2;
        // 用独立的对象编号起点重读 STEP 暂存文件。
        const auto reopened = invoke([&] { return readStep(temp, next); });
        const double expected = totalVolume(model);
        if (std::abs(totalVolume(reopened) - expected) > expected * 1e-5)
            throw std::runtime_error("STEP 重开后实体总体积不符");
    };
    storage::publishNewDrawing(dest, write, verify, FileFormat::Step);
}

/// 替换已有工作图并返回上一版备份的路径。
std::filesystem::path Document::save()
{
    if (!hasWorkingFile())
        throw std::logic_error("请先另存为新工程");
    return publish(path(), Output::Save);
}

/// 将工程写入暂存文件，经重开核对后按指定模式发布。
/// @param file 要发布的工程路径。
/// @param mode 另存、覆盖或副本模式。
std::filesystem::path Document::publish(const std::filesystem::path &file, Output mode) const
{
    auto &s = *state_;
    s.idle();
    const auto dest = QFileInfo(QString::fromStdWString(file.native())).absoluteFilePath();
    if (isStep(dest))
        throw std::invalid_argument("保存工程请使用 .agcad。要交换实体，请使用导出 STEP");
    const auto &model = *s.scene->model;
    // 把当前工作图和下一可分配句柄写进原生工程暂存文件。
    // 参数 temp 为原生工程的暂存路径。
    auto write = [&](const QString &temp) { invoke([&] { writeProject(temp, model, s.next); }); };
    // 重开暂存工程、校验持久句柄和模型内容，失败时抛出异常。
    // 参数 temp 为待重开的工程暂存路径。
    auto verify = [&](const QString &temp)
    {
        Handle next = 2;
        // 从暂存文件重建模型并核对持久句柄、几何和块定义，通过后才允许替换目标文件。
        // 按原生工程格式重读暂存文件，再与内存模型比较。
        auto reopened = invoke([&] { return readProject(temp, next); });
        if (s.next != next || reopened.layerIds != model.layerIds || !firstDifference(model.data, reopened.data).empty() ||
            !sameDefinitions(model, reopened))
            throw std::runtime_error("工程重开校验失败，取消保存");
    };
    if (mode == Output::Copy)
    {
        storage::publishNewDrawing(dest, write, verify);
        return {};
    }
    // 只有发布成功才切换工作路径和文件基线，并释放外部原件的读取保护。
    auto published = storage::publishWorkingDrawing(dest, write, verify, mode == Output::Save ? &s.baseline : nullptr);
    s.workingPath = dest;
    s.baseline = std::move(published.baseline);
    s.source.reset();
    return published.backup.toStdWString();
}
} // namespace agentcad::occt
