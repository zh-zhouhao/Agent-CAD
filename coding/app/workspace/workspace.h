#pragma once
#include "drawing/canvas.h"
#include "scripting/script_controller.h"
#include <QMainWindow>

class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QTabWidget;
class QTableWidget;

namespace ads
{
class CDockWidget;
}

namespace pythonoda
{
class DesktopDocks;
class ActionRegistry;
class PythonConsole;
class AssistantPanel;
class RecordingWindow;

class Workspace final : public QMainWindow
{
public:
    explicit Workspace(oda::Runtime &runtime, QString recoveryRoot = {});
    void loadPreferences(const QString &file);
    void offerRecovery();
    void restore(const QString &key);
    void checkpoint();
    void addDrawing(const QString &path = {});
    Canvas *current() const;
    ScriptController scripts;

protected:
    bool eventFilter(QObject *object, QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void closeEvent(QCloseEvent *event) override;

private:
    void buildActions();
    void updateToolDensity();
    QToolBar *toolsBar_ = nullptr;
    bool initialDockSizing_ = true;
    void syncActions();
    ActionRegistry *actions_;
    QComboBox *currentLayer_;
    QPushButton *assignLayer_;
    QPushButton *addLayer_;
    void buildPanels();
    QWidget *createLayers();
    QWidget *createProperties();
    QWidget *createConsole();
    void focusCommand();
    void createAssistantDock();
    void focusAssistant();
    AssistantPanel *assistantPanel_ = nullptr;
    ads::CDockWidget *assistantDock_ = nullptr;
    void createPythonDock();
    void focusPythonConsole();
    RecordingWindow *recorder_ = nullptr;
    PythonConsole *pythonConsole_ = nullptr;
    ads::CDockWidget *pythonDock_ = nullptr;
    void addPanelMenu(QMenu *view);
    QByteArray saveDockLayout() const;
    bool restoreDockLayout(const QByteArray &state);
    void resetDockLayout();
    DesktopDocks *docks_;
    ads::CDockWidget *consoleDock_;
    ads::CDockWidget *layersDock_;
    ads::CDockWidget *propertiesDock_;
    QByteArray defaultLayout_;
    void log(const QString &text);
    void sync();
    void command(const QString &line);
    enum class SaveMode
    {
        Save,
        SaveAs,
        Copy,
        Step
    };
    bool save(Canvas &canvas, SaveMode mode = SaveMode::Save);
    bool confirmClose(Canvas &canvas);
    void closeTab(int index);
    void attach(std::unique_ptr<Canvas> canvas);
    void discardRecovery(Canvas &canvas);
    QDir recoveryRoot_;
    void open();
    void remember(const QString &path);
    void populateRecent();
    void savePreferences();
    QString preferences_;
    QStringList recent_;
    QMenu *recentMenu_;
    void managePlugins();
    bool runPlugin(const QString &name);
    oda::Runtime &runtime_;
    QTabWidget *tabs_;
    QAction *grid_;
    QAction *snap_;
    QAction *ortho_;
    QLineEdit *input_;
    QStringList commands_;
    QString draft_;
    int historyIndex_ = 0;
    QPlainTextEdit *history_;
    void syncLayerActions();
    void filterLayers();
    QLineEdit *layerFilter_;
    QPushButton *lockLayer_;
    QPushButton *hideLayer_;
    QListWidget *layers_;
    QTableWidget *properties_;
    QLabel *selection_;
    QLabel *coords_;
    QLabel *summary_;
    int untitled_ = 0;
};
} // namespace pythonoda
