#pragma once
#include "recording/drawing_template.h"
#include <QPointer>
#include <QWidget>
#include <functional>

class QLabel;
class QPushButton;
class QComboBox;
class QLineEdit;
class QPlainTextEdit;
class QFormLayout;

namespace pythonoda
{
class Workspace;

class RecordingWindow final : public QWidget
{
public:
    explicit RecordingWindow(Workspace &host);
    void present();
    void sync();
    bool releaseDrawing(Canvas *page);
    bool confirmExit();

private:
    void start();
    bool finish();
    void resetParameters();
    void updatePreview();
    void updateTargets();
    void updateButtons();
    void play(bool fresh);
    void saveScript();
    void publish();
    void report(const QString &message, bool error = false);
    bool attempt(const std::function<void()> &task);
    Workspace &host_;
    QPointer<Canvas> source_, bound_;
    std::unique_ptr<DrawingTemplate> product_;
    QString summary_, exported_, manifest_;
    bool valid_ = false;
    std::set<Handle> selection_;
    std::size_t revision_ = 0;
    QMap<QString, QLineEdit *> fields_;
    QList<QComboBox *> choices_;
    QLabel *hint_, *state_, *destination_, *notice_, *binding_, *validation_;
    QPushButton *start_, *stop_, *cancel_, *indicator_, *reset_, *play_, *fresh_, *save_, *publish_, *load_;
    QLineEdit *command_;
    QFormLayout *parameters_, *targets_;
    QPlainTextEdit *preview_;
};
} // namespace pythonoda
