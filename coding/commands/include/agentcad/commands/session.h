#pragma once

#include <agentcad/commands/input.h>
#include <agentcad/occt/document.h>
#include <optional>
#include <set>

namespace agentcad
{
// 录制只保存成功写入的语义操作。原图句柄仅用于同一录制内部关联，导出时必须改写成局部变量。
struct RecordedEdit
{
    Edit operation;
    Handle result;
    std::wstring sourceType;
    std::optional<GeometryField> field;
};

struct RecordedCommand
{
    std::size_t revision;
    std::vector<RecordedEdit> edits;
};

using Recording = std::vector<RecordedCommand>;

// 一份文档一个命令上下文，原生界面和后续绑定层都通过此处提交编辑。
class Session final
{
public:
    /// 接管文档并初始化命令会话和模型快照。
    /// @param drawing 移交所有权的图纸文档。
    /// @param recovered 是否以未保存的恢复图身份打开。
    explicit Session(std::unique_ptr<occt::Document> drawing, bool recovered = false);

    /// 提供当前命令会话持有的工程文档。
    occt::Document &document() const
    {
        return *document_;
    }

    /// 提供会话当前的模型快照。
    const ModelSnapshot &model() const
    {
        return model_;
    }

    /// 提供当前图纸的选中对象句柄集合。
    const std::set<Handle> &selection() const
    {
        return selection_;
    }

    /// 返回当前绘制目标图层名。
    const std::wstring &layer() const
    {
        return layer_;
    }

    /// 判断当前会话能否向前撤销一次提交。
    bool canUndo() const
    {
        return cursor_ > 0;
    }

    /// 判断当前会话能否重做下一次提交。
    bool canRedo() const
    {
        return cursor_ + 1 < history_.size();
    }

    /// 根据当前修订与保存点判断图纸是否有未保存改动。
    bool modified() const
    {
        return history_[cursor_] != saved_;
    }

    /// 构造指定对象的属性修改，并在同一批次应用。
    /// @param ids 待改实体句柄。
    /// @param field 要替换的几何字段。
    /// @param value 经解析的坐标或数值。
    std::size_t setGeometry(const std::vector<Handle> &ids, GeometryField field, const FieldValue &value);
    /// 按目标包围盒尺寸和中心调整一个实体。
    /// @param id 实体句柄。
    /// @param center 期望的空间中心。
    /// @param size 期望的 X、Y、Z 包围盒尺寸。
    void editSolid(Handle id, Point3d center, Vector3d size);
    /// 为后续的绘制命令设置目标图层。
    /// @param name 文档中已有的图层名称。
    void chooseLayer(const std::wstring &name);
    /// 按指定方式替换、追加或移除选集中的实体。
    /// @param handles 待处理实体句柄。
    /// @param extend 是否追加到已有选集。
    /// @param remove 是否从选集中移除。
    void select(const std::vector<Handle> &handles, bool extend, bool remove);
    /// 解析完整命令行并分派图层、几何或历史操作。
    /// @param command 含命令和实参的输入文本。
    void execute(const QString &command);
    /// 在文档事务内运行复合命令，并在失败时恢复会话上下文。
    /// @param body 复合命令的执行回调。
    void runCommand(const std::function<void()> &body);
    /// 提交编辑批次，更新快照和录制，并返回受影响的句柄。
    /// @param batch 需要一起执行的编辑请求。
    std::vector<Handle> apply(const std::vector<Edit> &batch);

    /// 报告会话是否正在执行复合命令。
    bool busy() const
    {
        return running_;
    }

    /// 返回当前历史位置对应的修订编号。
    std::size_t revision() const
    {
        return history_[cursor_];
    }

    /// 为当前图纸开始一次新的录制。
    void startRecording();
    // 先验证能否完整生成脚本。失败时允许用户撤销不支持的操作后再次尝试。
    /// 复制当前有效的录制步骤，供生成脚本前检查。
    Recording recordedCommands() const;
    /// 关闭录制并返回当前分支中已提交的步骤。
    Recording stopRecording();

    /// 报告当前会话是否正在收集录制步骤。
    bool recording() const
    {
        return capture_.has_value();
    }

    /// 返回已有的有效录制步骤数。
    std::size_t recordedCount() const
    {
        return capture_ ? capture_->count : 0;
    }

    /// 另存工作图并将当前修订标记为保存点。
    /// @param path 新工作图路径。
    void saveAs(const std::filesystem::path &path);
    /// 保存已建立的工作图并返回旧版备份路径。
    std::filesystem::path save();
    // 工程副本完整保留图层、二维图元与拓扑。STEP 仅交换三维实体，两个操作都不改变保存点。
    /// 输出独立原生副本，保留原会话的保存点。
    /// @param path 新副本路径。
    void saveCopy(const std::filesystem::path &path) const;
    /// 把文档实体交给内核导出为 STEP。
    /// @param path 新 STEP 文件路径。
    void exportStep(const std::filesystem::path &path) const;

private:
    struct Capture
    {
        Recording history;
        std::size_t count = 0;
        std::vector<RecordedEdit> pending;
    };

    std::optional<Capture> capture_;
    /// 把一批已执行编辑及其对象引用收集为待提交录制条目。
    /// @param batch 原始编辑批次。
    /// @param results 与编辑对应的结果句柄。
    void captureBatch(const std::vector<Edit> &batch, const std::vector<Handle> &results);
    /// 为成功的编辑分配新修订，并同步撤销分支与录制。
    void recordEdit();
    /// 同步模型快照、绘制图层和可见选集。
    void refresh();
    std::unique_ptr<occt::Document> document_;
    ModelSnapshot model_;
    std::set<Handle> selection_;
    std::wstring layer_;
    bool running_ = false;
    // 相同撤销深度可能是不同分支。每次提交分配新编号，只有真正回到保存点才清除星标。
    std::vector<std::size_t> history_{0};
    std::size_t cursor_ = 0;
    std::size_t latest_ = 0;
    std::optional<std::size_t> saved_ = 0;
};
} // namespace agentcad
