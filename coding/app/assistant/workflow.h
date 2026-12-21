#pragma once
#include "scripting/script_controller.h"
#include <agentcad/assistant/agent_protocol.h>
#include <agentcad/assistant/chat_client.h>

namespace agentcad
{
// 一次任务只绑定一张图和一个版本，网络等待期间不打开事务、不持有 Python 代理。
class AssistantWorkflow final
{
public:
    /// 建立助手工作流与本地脚本、当前图纸查询的 连接。
    /// @param scripts 执行本地工具的脚本控制器。
    /// @param current 返回当前画布的回调。
    explicit AssistantWorkflow(ScriptController &scripts, std::function<Canvas *()> current);
    enum class State
    {
        Idle,
        Waiting,
        Preview,
        Applying
    };
    std::function<void(State, const QString &)> notify;
    std::function<void()> configure;

    using ConnectionProvider = std::function<assistant::Connection()>;
    /// 捕获本轮图纸上下文，分派本地动作、模型对话或规则分析。
    /// @param rule 当前选择的孔位规则。
    /// @param task 用户任务。
    /// @param connection 按需提供模型连接配置的回调。
    /// @param localIntent 无模型时要执行的本地意图。
    /// @param chatOnly 是否只进行对话。
    /// @param authorized 是否授权向模型发送请求。
    void start(const QJsonObject &rule, const QString &task, const ConnectionProvider &connection, const QString &localIntent, bool chatOnly = false,
               bool authorized = false);
    /// 取消可中止的任务或方案。
    /// @param reason 显示的取消原因。
    void cancel(const QString &reason);
    /// 在文档、修订或选集变化时清理失效的对话上下文和方案。
    void sync();
    /// 确认当前方案并调用本地应用入口完成图纸事务。
    void confirm();
    /// 在当前有效的方案上定位预览几何。
    void locatePreview();
    /// 清空跨轮对话、待补全草稿及最近对象上下文。
    void resetConversation();

    /// 判断当前是否有可定位的方案预览叠加层。
    bool hasOverlay() const
    {
        return state_ == State::Preview && overlay_;
    }

    /// 返回助手工作流的当前阶段。
    State state() const
    {
        return state_;
    }

private:
    /// 检查等待中的任务或待确认方案是否仍适用于当前图纸。
    bool valid() const;
    /// 发送阶段性模型请求，并根据返回的意图继续本地处理。
    /// @param stage 当前协议阶段。
    /// @param summary 可向模型发送的规则或统计摘要。
    void post(assistant::Stage stage, const QJsonObject &summary);
    /// 在绑定的图纸上执行本地助手动作并解析结果。
    /// @param name 宿主 Python 动作名称。
    /// @param args 传给工具的 JSON 参数。
    QJsonObject tool(const std::string &name, const QJsonObject &args = {});
    /// 调用本地规划器，处理只读结果或保存待确认的方案。
    /// @param intent 通过校验的操作意图。
    /// @param arguments 本轮操作参数。
    void preview(const QString &intent, const QJsonObject &arguments = {});
    /// 更新工作流当前阶段并通知面板。
    /// @param state 要进入的阶段。
    /// @param text 展示给用户的说明。
    void publish(State state, const QString &text);
    /// 把本轮已发送任务与简短回复记录到有界对话历史。
    /// @param response 可以保存为助手回复的摘要。
    void remember(const QString &response);
    /// 保存本地工具给出的焦点对象及其上下文版本。
    /// @param result 本地工具结果。
    void focus(const QJsonObject &result);
    /// 把本地生成的几何方案转换成画布预览图元。
    /// @param shape 含圆参数或多段线坐标的预览对象。
    void showGeometry(const QJsonObject &shape);
    /// 为当前孔位规则生成可显示的来源和公差摘要。
    QString ruleSummary() const;
    /// 关闭本轮请求，移除预览并重置临时任务数据。
    /// @param text 结束时显示的结果或原因。
    void finish(const QString &text);
    ScriptController &scripts_;
    std::function<Canvas *()> current_;
    assistant::ChatClient client_{nullptr};
    assistant::Connection connection_;
    State state_ = State::Idle;
    QPointer<Canvas> page_;
    std::size_t revision_ = 0;
    std::set<Handle> selection_;
    QJsonObject rule_, pending_;
    QString task_, checkDetail_;
    // 消息历史不含助手在本机读取的数值。对象引用只在同一图纸版本中有意义。
    QJsonArray recent_;
    QJsonObject draft_;
    QString focus_;
    QPointer<Canvas> contextPage_;
    std::size_t contextRevision_ = 0;
    bool sent_ = false;
    bool overlay_ = false;
    bool chatOnly_ = false;
};
} // namespace agentcad
