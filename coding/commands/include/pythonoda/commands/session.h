#pragma once

#include <QString>
#include <pythonoda/oda/drawing.h>
#include <set>

namespace pythonoda
{
// 一份文档一个命令上下文，原生界面和后续绑定层都通过此处提交编辑。
class Session final
{
public:
    explicit Session(std::unique_ptr<oda::Drawing> drawing);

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

    bool modified() const
    {
        return revision_ != 0;
    }

    void chooseLayer(const std::wstring &name);
    void select(const std::vector<Handle> &handles, bool extend, bool remove);
    void execute(const QString &command);
    void runCommand(const std::function<void()> &body);
    std::vector<Handle> apply(const std::vector<oda::Edit> &batch);
    void saveCopy(const std::filesystem::path &path) const;

private:
    void refresh();
    std::unique_ptr<oda::Drawing> drawing_;
    ModelSnapshot model_;
    std::set<Handle> selection_;
    std::wstring layer_;
    bool running_ = false;
    std::size_t revision_ = 0;
};
} // namespace pythonoda
