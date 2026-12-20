#pragma once

#include <QString>
#include <optional>
#include <pythonoda/oda/drawing.h>
#include <set>

namespace pythonoda
{
namespace input
{
double number(const QString &text);
Point3d point(const QString &text);
} // namespace input

// 录制只保存成功写入的语义操作。原图句柄仅用于同一录制内部关联，导出时必须改写成局部变量。
struct RecordedEdit
{
    oda::Edit operation;
    Handle result;
    std::wstring sourceType;
    std::optional<oda::GeometryField> field;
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
    explicit Session(std::unique_ptr<oda::Drawing> drawing, bool recovered = false);

    oda::Drawing &drawing() const
    {
        return *drawing_;
    }

    const ModelSnapshot &model() const
    {
        return model_;
    }

    const std::set<Handle> &selection() const
    {
        return selection_;
    }

    const std::wstring &layer() const
    {
        return layer_;
    }

    bool canUndo() const
    {
        return cursor_ > 0;
    }

    bool canRedo() const
    {
        return cursor_ + 1 < history_.size();
    }

    bool modified() const
    {
        return history_[cursor_] != saved_;
    }

    std::size_t setGeometry(const std::vector<Handle> &ids, oda::GeometryField field, const oda::FieldValue &value);
    void chooseLayer(const std::wstring &name);
    void select(const std::vector<Handle> &handles, bool extend, bool remove);
    void execute(const QString &command);
    void runCommand(const std::function<void()> &body);
    std::vector<Handle> apply(const std::vector<oda::Edit> &batch);

    bool busy() const
    {
        return running_;
    }

    std::size_t revision() const
    {
        return history_[cursor_];
    }

    void startRecording();
    // 先验证能否完整生成脚本。失败时允许用户撤销不支持的操作后再次尝试。
    Recording recordedCommands() const;
    Recording stopRecording();

    bool recording() const
    {
        return capture_.has_value();
    }

    std::size_t recordedCount() const
    {
        return capture_ ? capture_->count : 0;
    }

    void saveAs(const std::filesystem::path &path);
    std::filesystem::path save();
    void saveCopy(const std::filesystem::path &path) const;

private:
    struct Capture
    {
        Recording history;
        std::size_t count = 0;
        std::vector<RecordedEdit> pending;
    };

    std::optional<Capture> capture_;
    void captureBatch(const std::vector<oda::Edit> &batch, const std::vector<Handle> &results);
    void recordEdit();
    void refresh();
    std::unique_ptr<oda::Drawing> drawing_;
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
} // namespace pythonoda
