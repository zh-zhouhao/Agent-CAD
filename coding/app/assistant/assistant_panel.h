#pragma once
#include "assistant/gateway_key.h"
#include "assistant/workflow.h"
#include <QWidget>
#include <agentcad/assistant/knowledge.h>

class QTabWidget;
class QComboBox;
class QPlainTextEdit;
class QLineEdit;
class QTextEdit;
class QLabel;
class QPushButton;
class QCheckBox;
class QSpinBox;

namespace agentcad
{
class Workspace;

class AssistantPanel final : public QWidget
{
public:
    /// 构建 AI 助手对话、方案预览和设置面板。
    /// @param window 拥有面板和当前图纸的工作区。
    /// @param preferences 工作区配置文件路径。
    AssistantPanel(Workspace &window, const QString &preferences);
    /// 使面板与当前文档、选集及工作流状态同步。
    void sync();
    /// 切换到对话页并聚焦任务输入框。
    void focusTask();
    /// 取消连接测试和当前助手任务，清理预览。
    void cancel();

private:
    /// 处理任务输入框的发送快捷键，并转发其余事件。
    /// @param watched 收到事件的 Qt 对象。
    /// @param event 输入或其他 Qt 事件。
    bool eventFilter(QObject *watched, QEvent *event) override;
    /// 重置本地会话上下文，清空输入与输出并恢复欢迎区。
    void resetChat();
    /// 向对话输出追加带角色和颜色的纯文本消息。
    /// @param speaker 说话角色的显示名称。
    /// @param text 消息正文。
    /// @param color 角色标签颜色。
    void appendMessage(const QString &speaker, const QString &text, const QColor &color);
    /// 载入并校验本地知识库，成功时更新规则列表。
    /// @param path 知识库 JSON 路径。
    void load(const QString &path);
    /// 构建知识库选择、匹配和规则范围设置界面。
    QWidget *knowledgeTab();
    /// 组装知识库与模型连接设置页。
    /// @param preferences 工作区配置文件路径。
    QWidget *settingsPage(const QString &preferences);
    /// 展示当前所选规则的适用范围和孔位尺寸摘要。
    void describe();
    /// 收集任务、知识规则和 Agent 配置，启动模型驱动工作流。
    void start();
    /// 组装当前连接配置，并按需取得已保存的密钥。
    assistant::Connection connection() const;
    /// 向配置的网关发送固定问候，验证连接和回复格式。
    void testConnection(bool checkTools);
    /// 取消正在进行的连接测试并恢复测试按钮状态。
    void stopTest();
    /// 构建模型地址、密钥、授权和连接测试界面。
    /// @param preferences 读写设置的工作区配置路径。
    QWidget *modelTab(const QString &preferences);
    Workspace &window_;
    QPointer<Canvas> bound_;
    GatewayKey keys_;
    AssistantWorkflow flow_;
    assistant::AgentRuntime probe_;
    bool testing_ = false;
    QVector<assistant::Entry> entries_;
    QTabWidget *tabs_, *settings_;
    QPlainTextEdit *task_;
    QTextEdit *output_;
    QWidget *welcome_;
    QString lastTask_;
    QLineEdit *endpoint_, *model_, *key_;
    QLabel *rule_, *status_, *target_, *testResult_;
    QComboBox *source_, *scope_;
    QPushButton *locate_, *send_, *confirm_, *cancel_, *test_, *testTools_;
    QCheckBox *consent_, *chatOnly_, *allowMutations_, *showTools_, *shareDetails_;
    QSpinBox *maxTurns_;
};
} // namespace agentcad
