#pragma once
#include <QPlainTextEdit>
#include <functional>

namespace pythonoda::ui
{
void configureCode(QPlainTextEdit *edit);

class PythonPrompt final : public QPlainTextEdit
{
public:
    PythonPrompt();
    std::function<void()> submit;
    std::function<void(int)> recall;
    std::function<void(const QString &)> transfer;

protected:
    void keyPressEvent(QKeyEvent *event) override;
    void insertFromMimeData(const QMimeData *mime) override;
};

class PythonEditor final : public QPlainTextEdit
{
public:
    PythonEditor();
    std::function<void()> submit;

protected:
    void keyPressEvent(QKeyEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    void layoutNumbers();
    QWidget *numbers_;
};
} // namespace pythonoda::ui
