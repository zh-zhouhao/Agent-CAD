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

namespace agentcad
{
class DesktopDocks;
class ActionRegistry;
class PythonConsole;
class AssistantPanel;
class RecordingWindow;

// 主窗口统一管理图纸标签、面板、操作入口和文件流程。每张图的绘制状态由其 Canvas 持有。
class Workspace final : public QMainWindow
{
public:
    /// 初始化窗口、恢复定时器、停靠面板和操作入口。
    /// @param recoveryRoot 恢复根目录，留空时使用应用本地数据目录。
    explicit Workspace(QString recoveryRoot = {});
    /// 读取最近文件、窗口位置、绘图偏好和停靠布局。
    /// @param file 工作区配置文件路径。
    void loadPreferences(const QString &file);
    /// 提示用户恢复未正常关闭的图纸。
    void offerRecovery();
    /// 按从新到旧的顺序读取可用恢复版本，并以未保存图纸打开。
    /// @param key 待恢复条目的目录键。
    void restore(const QString &key);
    /// 扫描打开的图纸，为需要恢复保护的修订创建检查点。
    void checkpoint();
    /// 打开已有图纸或创建空图，并切换到对应标签。
    /// @param path 已有文件路径，留空时新建。
    void addDrawing(const QString &path = {});
    /// 返回当前选中的图纸画布，未开图时为空。
    Canvas *current() const;
    ScriptController scripts;

protected:
    /// 处理命令输入框的取消和历史浏览快捷键。
    /// @param object 收到键盘事件的对象。
    /// @param event 需要检查的 Qt 事件。
    bool eventFilter(QObject *object, QEvent *event) override;
    /// 窗口尺寸变化后，按可用宽度调整工具栏。
    /// @param event Qt 尺寸变化事件。
    void resizeEvent(QResizeEvent *event) override;
    /// 窗口首次显示时，按最终尺寸调整默认分栏。
    /// @param event Qt 窗口显示事件。
    void showEvent(QShowEvent *event) override;
    /// 退出前逐图处理未保存改动，成功后清理并保存偏好。
    /// @param event 可接受或拒绝的 Qt 关闭事件。
    void closeEvent(QCloseEvent *event) override;

private:
    /// 创建菜单、工具栏、快捷键和状态栏开关，并绑定行为。
    void buildActions();
    /// 按窗口宽度调整常用工具的文字、图标和可见性。
    void updateToolDensity();
    QToolBar *toolsBar_ = nullptr;
    bool initialDockSizing_ = true;
    /// 按当前图纸、可撤销状态和选集更新界面动作。
    void syncActions();
    ActionRegistry *actions_;
    QComboBox *currentLayer_;
    QPushButton *assignLayer_;
    QPushButton *addLayer_;
    /// 创建图纸、图层、属性和命令面板，并建立默认停靠布局。
    void buildPanels();
    /// 创建图层列表、筛选和图层操作入口。
    QWidget *createLayers();
    /// 创建对象属性表，并接通双击生成编辑指令的交互。
    QWidget *createProperties();
    /// 创建命令历史和输入区，连接键盘提交与历史处理。
    QWidget *createConsole();
    /// 显示并激活命令面板，然后聚焦命令输入框。
    void focusCommand();
    /// 首次需要时创建 AI 助手浮动面板。
    void createAssistantDock();
    /// 显示并激活助手面板，焦点移到任务输入。
    void focusAssistant();
    AssistantPanel *assistantPanel_ = nullptr;
    ads::CDockWidget *assistantDock_ = nullptr;
    /// 首次需要时创建独立的 Python 控制台停靠面板。
    void createPythonDock();
    /// 显示并激活 Python 控制台，焦点移到其输入区域。
    void focusPythonConsole();
    RecordingWindow *recorder_ = nullptr;
    PythonConsole *pythonConsole_ = nullptr;
    ads::CDockWidget *pythonDock_ = nullptr;
    /// 在视图菜单加入停靠面板开关、聚焦命令及重置布局。
    /// @param view 承载这些动作的视图菜单。
    void addPanelMenu(QMenu *view);
    /// 按当前布局版本序列化停靠管理器的状态。
    QByteArray saveDockLayout() const;
    /// 恢复有效的停靠布局，必要时先注册惰性面板。
    /// @param state 持久化的布局字节。
    bool restoreDockLayout(const QByteArray &state);
    /// 恢复预存的默认布局并重新分配分栏尺寸。
    void resetDockLayout();
    DesktopDocks *docks_;
    ads::CDockWidget *consoleDock_;
    ads::CDockWidget *layersDock_;
    ads::CDockWidget *propertiesDock_;
    QByteArray defaultLayout_;
    /// 把命令、结果或诊断追加到命令历史，并按需显示状态提示。
    /// @param text 要记录的消息。
    void log(const QString &text);
    /// 根据当前画布重建图层、对象属性、摘要和相关工具状态。
    void sync();
    /// 把用户输入分派给插件或当前画布，并回显命令结果。
    /// @param line 要执行的命令行文本。
    void command(const QString &line);
    enum class SaveMode
    {
        Save,
        SaveAs,
        Copy,
        Step
    };
    /// 按保存、另存、副本或 STEP 导出模式处理当前图纸。
    /// @param canvas 要保存或导出的画布。
    /// @param mode 本次文件操作模式。
    bool save(Canvas &canvas, SaveMode mode = SaveMode::Save);
    /// 在关闭前处理修改未保存的图纸，返回能否关图。
    /// @param canvas 待关闭的画布。
    bool confirmClose(Canvas &canvas);
    /// 询问是否关闭指定图纸标签，并释放关联界面与会话。
    /// @param index 标签页索引。
    void closeTab(int index);
    /// 连接画布与窗口的回调，再将画布交给图纸标签容器。
    /// @param canvas 移交给标签容器的画布。
    void attach(std::unique_ptr<Canvas> canvas);
    /// 清理指定画布的恢复副本并报告删除失败。
    /// @param canvas 要清理恢复数据的画布。
    void discardRecovery(Canvas &canvas);
    QDir recoveryRoot_;
    /// 显示打开文件对话框，并将选定路径交给工作区。
    void open();
    /// 更新最近文件列表中的路径和顺序。
    /// @param path 要记住的工作图路径。
    void remember(const QString &path);
    /// 在文件菜单打开时重建最近文件列表及其打开动作。
    void populateRecent();
    /// 将工作区几何、最近文件和用户操作偏好写入配置。
    void savePreferences();
    QString preferences_;
    QStringList recent_;
    QMenu *recentMenu_;
    /// 打开插件管理器，提供清单加载和启用状态切换。
    void managePlugins();
    /// 收集插件命令参数，确认后在当前图纸运行该命令。
    /// @param name 已注册的插件命令名。
    bool runPlugin(const QString &name);
    QTabWidget *tabs_;
    QAction *grid_;
    QAction *snap_;
    QAction *ortho_;
    QLineEdit *input_;
    QStringList commands_;
    QString draft_;
    int historyIndex_ = 0;
    QPlainTextEdit *history_;
    /// 按当前图层、锁定状态和选集更新图层操作按钮。
    void syncLayerActions();
    /// 按过滤输入控制图层行的可见性，再同步图层动作。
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
} // namespace agentcad
