#pragma once

#include <QStackedWidget>
#include <unordered_map>

namespace pythonoda
{
class Canvas;
class ScriptController;
class ConsolePage;

// 控制台在独立的 ADS 窗口内，每张图拥有自己的输出、历史、单行草稿和多行编辑器。
class PythonConsole final : public QStackedWidget
{
public:
    explicit PythonConsole(ScriptController &scripts);
    void bind(Canvas *canvas);
    void forget(Canvas *canvas);
    void focusInput();
    void runFile(const QString &file);

private:
    ScriptController &scripts_;
    QWidget *empty_;
    std::unordered_map<Canvas *, ConsolePage *> pages_;
};
} // namespace pythonoda
