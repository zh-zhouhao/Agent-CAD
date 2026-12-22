#pragma once
#include <QSet>
#include <agentcad/assistant/chat_client.h>
#include <agentcad/assistant/tool_registry.h>

namespace agentcad::assistant
{
// 只有 output 可以回传网关。确认凭据、预览几何与对象身份由宿主独立保管。
struct ToolExecution
{
    QJsonObject output;
    QString detail;
    bool pending = false;
    bool important = false;
};

struct AgentEvent
{
    enum class Kind
    {
        Status,
        ToolFinished,
        ConfirmationRequired,
        Completed,
        Failed
    };
    Kind kind;
    QString text;
    QString tool;
    bool important = false;
};

/// 与画布和脚本引擎无关。每次 start 对应一条用户消息，可暂停多次，每次确认只消费一个调用。
class AgentRuntime final
{
public:
    using ToolExecutor = std::function<ToolExecution(const QString &, const QJsonObject &)>;
    std::function<void(const AgentEvent &)> event;

    void start(const Connection &connection, const QString &instructions, QJsonArray history, ToolRegistry registry, ToolExecutor executor,
               int maxTurns);
    void cancel();
    void resume(const QJsonObject &output);

    bool awaitingConfirmation() const
    {
        return !pending_.isEmpty();
    }

private:
    void post();
    void handle(const ModelTurn &turn);
    void notify(AgentEvent::Kind kind, const QString &text, const QString &tool = {}, bool important = false);
    void fail(const QString &message);

    ChatClient client_{nullptr};
    Connection connection_;
    Api api_ = Api::ChatCompletions;
    ToolRegistry registry_;
    ToolExecutor executor_;
    QJsonArray history_;
    QSet<QString> callIds_;
    QSet<QByteArray> committed_;
    QByteArray pendingKey_;
    QString pending_;
    QString instructions_;
    int turns_ = 0;
    int maxTurns_ = 8;
    quint64 generation_ = 0;
};
} // namespace agentcad::assistant
