#pragma once
#include "assistant/gateway_key.h"
#include "assistant/workflow.h"
#include <QWidget>
#include <pythonoda/assistant/knowledge.h>

class QTabWidget;
class QComboBox;
class QPlainTextEdit;
class QLineEdit;
class QTextEdit;
class QLabel;
class QPushButton;
class QCheckBox;

namespace pythonoda
{
class Workspace;

class AssistantPanel final : public QWidget
{
public:
    AssistantPanel(Workspace &window, const QString &preferences);
    void sync();
    void focusTask();
    void cancel();

private:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void resetChat();
    void appendMessage(const QString &speaker, const QString &text, const QColor &color);
    void load(const QString &path);
    QWidget *knowledgeTab();
    QWidget *settingsPage(const QString &preferences);
    void describe();
    void start(bool useModel);
    assistant::Connection connection() const;
    void testConnection();
    void stopTest();
    QWidget *modelTab(const QString &preferences);
    Workspace &window_;
    QPointer<Canvas> bound_;
    GatewayKey keys_;
    AssistantWorkflow flow_;
    assistant::ChatClient probe_{nullptr};
    bool testing_ = false;
    QVector<assistant::Entry> entries_;
    QTabWidget *tabs_, *settings_;
    QPlainTextEdit *task_;
    QTextEdit *output_;
    QWidget *welcome_;
    QString lastTask_;
    QLineEdit *endpoint_, *model_, *key_;
    QLabel *rule_, *status_, *target_, *testResult_;
    QComboBox *source_, *scope_, *localIntent_;
    QPushButton *locate_, *send_, *local_, *confirm_, *cancel_, *test_;
    QCheckBox *consent_, *chatOnly_;
};
} // namespace pythonoda
