#pragma once

#include <agentcad/core/edit.h>
#include <filesystem>
#include <functional>
#include <memory>

namespace agentcad::occt
{
struct Scene;

// 每份工程独立拥有模型、撤销历史和文件基线。创建空白工程不依赖任何进程级服务。
class Document final
{
public:
    Document();
    static std::unique_ptr<Document> open(const std::filesystem::path &path);
    static std::unique_ptr<Document> recover(const std::filesystem::path &snapshot);

    Document(const Document &) = delete;
    Document &operator=(const Document &) = delete;
    ~Document();

    [[nodiscard]] ModelSnapshot snapshot() const;
    // 只读检查真实体积干涉，不生成交集实体，不修改撤销记录。
    [[nodiscard]] bool interferes(Handle first, Handle second) const;
    // 每个批次最多形成一条撤销记录。任何一个操作失败都要回滚前面已完成的写入。
    std::vector<Handle> apply(const std::vector<Edit> &changes);
    // 返回偏移或修剪完成后的曲线几何，不分配句柄，也不创建撤销记录。
    [[nodiscard]] std::vector<EntityInfo> previewCurve(const Edit &change) const;
    // 复合命令延迟到第一次写入才启动事务，返回是否有编辑。
    bool atomic(const std::function<void()> &body);
    bool undo();
    bool redo();
    // 只有本会话另存出来的工作图允许继续保存。外部打开的原件始终走新路径。
    std::filesystem::path path() const;
    bool hasWorkingFile() const;
    void saveAs(const std::filesystem::path &path);
    std::filesystem::path save();
    // 工程副本完整保留图层、二维图元与拓扑。STEP 仅交换三维实体，两个操作都不改变保存点。
    void saveCopy(const std::filesystem::path &path) const;
    void exportStep(const std::filesystem::path &path) const;

private:
    enum class Output
    {
        Copy,
        SaveAs,
        Save
    };
    std::filesystem::path publish(const std::filesystem::path &path, Output mode) const;
    friend class Viewport;
    struct State;
    std::unique_ptr<State> state_;
    // 视口仅订阅已提交的场景，不持有工程文件、命令事务或撤销栈。
    std::shared_ptr<const Scene> scene() const;
};
} // namespace agentcad::occt
