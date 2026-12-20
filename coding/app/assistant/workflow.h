#pragma once
#include "scripting/script_controller.h"
#include <pythonoda/assistant/agent_protocol.h>
#include <pythonoda/assistant/chat_client.h>

namespace pythonoda
{
// 一次任务只绑定一张图和一个版本，网络等待期间不打开事务、不持有 Python 代理。
class AssistantWorkflow final
{
public:
    explicit AssistantWorkflow(ScriptController &scripts, std::function<Canvas *()> current);
    enum class State
    {
        Idle,
        Waiting,
        Preview,
        Applying
    };
    std::function<void(State, const QString &)> notify;

    void start(const QJsonObject &rule, const QString &task, const assistant::Connection *connection, const QString &localIntent,
               bool chatOnly = false);
    void cancel(const QString &reason);
    void sync();
    void confirm();
    void locateCircle();

    bool circlePreview() const
    {
        return state_ == State::Preview && pending_.value("intent") == "draw_circle";
    }

    State state() const
    {
        return state_;
    }

private:
    bool valid() const;
    void post(assistant::Stage stage, const QJsonObject &summary);
    QJsonObject tool(const std::string &name, const QJsonObject &args = {});
    void preview(const QString &intent, const QJsonObject &arguments = {});
    void publish(State state, const QString &text);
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
    QString task_;
    bool chatOnly_ = false;
};
} // namespace pythonoda
