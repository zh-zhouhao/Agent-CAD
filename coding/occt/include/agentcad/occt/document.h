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
    /// 创建独立的空白工程及其场景和历史。
    Document();
    /// 以外部来源身份打开工程、备份或 STEP 图纸。
    /// @param path 要打开的路径。
    static std::unique_ptr<Document> open(const std::filesystem::path &path);
    /// 从快照创建恢复文档，后续保存时另选工作路径。
    /// @param snapshot 要读取的恢复快照路径。
    static std::unique_ptr<Document> recover(const std::filesystem::path &snapshot);

    /// 禁止复制具有独立历史和文件状态的工程。
    /// 第 1 个参数为尝试复制的工程。
    Document(const Document &) = delete;
    /// 禁止复制赋值，避免替换已有工程的所有权和历史。
    /// 第 1 个参数为尝试赋值的工程。
    Document &operator=(const Document &) = delete;
    /// 销毁工程状态并释放文件来源对象。
    ~Document();

    /// 返回当前模型的值快照，事务内也可读取暂存编辑。
    [[nodiscard]] ModelSnapshot snapshot() const;
    // 只读检查真实体积干涉，不生成交集实体，不修改撤销记录。
    /// 检查两个实体是否存在正体积的重叠。
    /// @param first 第一实体句柄。
    /// @param second 第二实体句柄。
    [[nodiscard]] bool interferes(Handle first, Handle second) const;
    /// 按需检查拓扑并计算真实表面积、体积和均质体质心。允许查询锁定图层。
    [[nodiscard]] SolidInspection inspectSolid(Handle id) const;
    /// 返回两个不同三维实体之间的最小空间间距与一组最近点。
    [[nodiscard]] Clearance clearance(Handle first, Handle second) const;
    // 每个批次最多形成一条撤销记录。任何一个操作失败都要回滚前面已完成的写入。
    /// 按顺序应用编辑批次，并返回内核给出的结果句柄。
    /// @param changes 待执行的编辑请求。
    std::vector<Handle> apply(const std::vector<Edit> &changes);
    // 返回偏移或修剪完成后的曲线几何，不分配句柄，也不创建撤销记录。
    /// 计算偏移或修剪的预览几何。
    /// @param change 待预览的曲线操作。
    [[nodiscard]] std::vector<EntityInfo> previewCurve(const Edit &change) const;
    // 复合命令延迟到第一次写入才启动事务，返回是否有编辑。
    /// 执行原子命令，在成功时一次发布模型并登记撤销记录。
    /// @param body 事务范围内执行的回调。
    bool atomic(const std::function<void()> &body);
    /// 恢复上一份已提交模型，并保存当前版本供重做。
    bool undo();
    /// 还原最近撤销的提交。
    bool redo();
    // 只有本会话另存出来的工作图允许继续保存。外部打开的原件始终走新路径。
    /// 返回当前工作路径，未另存时返回外部来源路径。
    std::filesystem::path path() const;
    /// 判断工程是否已经绑定可继续保存的工作图。
    bool hasWorkingFile() const;
    /// 发布新工作图并记录保存基线。
    /// @param path 另存为的工作图路径。
    void saveAs(const std::filesystem::path &path);
    /// 替换已有工作图并返回上一版备份的路径。
    std::filesystem::path save();
    // 工程副本完整保留图层、二维图元与拓扑。STEP 仅交换三维实体，两个操作都不改变保存点。
    /// 发布可独立重开的工程副本。
    /// @param path 新副本路径。
    void saveCopy(const std::filesystem::path &path) const;
    /// 导出并验证工程中的封闭三维实体。
    /// @param path 新 STEP 文件路径。
    void exportStep(const std::filesystem::path &path) const;

private:
    enum class Output
    {
        Copy,
        SaveAs,
        Save
    };
    /// 将工程写入暂存文件，经重开核对后按指定模式发布。
    /// @param path 要发布的工程路径。
    /// @param mode 另存、覆盖或副本模式。
    std::filesystem::path publish(const std::filesystem::path &path, Output mode) const;
    friend class Viewport;
    struct State;
    std::unique_ptr<State> state_;
    // 视口仅订阅已提交的场景，不持有工程文件、命令事务或撤销栈。
    /// 提供视口共享的已提交场景。
    std::shared_ptr<const Scene> scene() const;
};
} // namespace agentcad::occt
