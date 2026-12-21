#include "workspace/workspace.h"
#include "assistant/assistant_panel.h"
#include "ui/icons.h"
#include <QAction>
#include <QFileInfo>
#include <QLabel>
#include <QLineEdit>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTimer>

namespace agentcad
{
/// 初始化窗口、恢复定时器、停靠面板和操作入口。
/// @param recoveryRoot 恢复根目录，留空时使用应用本地数据目录。
Workspace::Workspace(QString recoveryRoot)
{
    recoveryRoot_ =
        QDir(recoveryRoot.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/recovery" : recoveryRoot);
    auto *timer = new QTimer(this);
    timer->setInterval(5 * 60 * 1000);
    connect(timer, &QTimer::timeout, this, &Workspace::checkpoint);
    timer->start();
    resize(1360, 820);
    // “视图”菜单需要先取得停靠面板，sync() 则同时依赖面板和动作。
    buildPanels();
    buildActions();
    sync();
    log("Open CASCADE  ·  工程 .agcad  ·  支持打开和导出 STEP 三维实体");
    log("中键平移  ·  滚轮缩放  ·  Esc 取消  ·  F1 命令帮助");
}

/// 返回当前选中的图纸画布，未开图时为空。
Canvas *Workspace::current() const
{
    return static_cast<Canvas *>(tabs_->currentWidget());
}

/// 打开已有图纸或创建空图，并切换到对应标签。
/// @param path 已有文件路径，留空时新建。
void Workspace::addDrawing(const QString &path)
{
    if (!path.isEmpty())
    {
        const auto absolute = QFileInfo(path).absoluteFilePath();
        for (int i = 0; i < tabs_->count(); ++i)
        {
            auto *openPage = static_cast<Canvas *>(tabs_->widget(i));
            if (absolute.compare(openPage->path(), Qt::CaseInsensitive) == 0)
            {
                tabs_->setCurrentIndex(i);
                remember(openPage->path());
                log("已切换至打开的工作图   " + openPage->title);
                return;
            }
        }
    }
    // 先获得完整文档和视图，再切换标签。打开失败时保留前一张图。
    auto db = path.isEmpty() ? std::make_unique<occt::Document>() : occt::Document::open(path.toStdWString());
    auto canvas = std::make_unique<Canvas>(std::move(db), path.isEmpty() ? QString("未命名 %1").arg(++untitled_) : QFileInfo(path).fileName());
    attach(std::move(canvas));
}

/// 连接画布与窗口的回调，再将画布交给图纸标签容器。
/// @param canvas 移交给标签容器的画布。
void Workspace::attach(std::unique_ptr<Canvas> canvas)
{
    // 把画布的曲线预览请求转交给当前页的文档。
    // 参数 edit 为要预览的曲线编辑。
    canvas->previewCurve = [page = canvas.get()](const Edit &edit) { return page->session.document().previewCurve(edit); };
    canvas->setGuides(grid_->isChecked());
    canvas->setSnapping(snap_->isChecked());
    canvas->setOrtho(ortho_->isChecked());
    // 把画布收到的普通输入转到 CAD 命令行。
    // 参数 text 为待插入命令行的文字。
    canvas->typeCommand = [this](const QString &text)
    {
        focusCommand();
        input_->insert(text);
    };
    // 将画布发来的消息写入工作区日志。
    // 参数 message 为要写入的消息。
    canvas->note = [this](const auto &message) { log(message); };
    // 画布工具切换后刷新动作，并复核助手方案是否仍可确认。
    canvas->toolChanged = [this]
    {
        syncActions();
        // 进入绘图工具时即使版本不变，也必须使待确认的助手方案失效。
        if (assistantPanel_)
            assistantPanel_->sync();
    };
    // 画布通知状态变化后同步工作区面板和动作。
    canvas->changed = [this] { sync(); };
    // 画布更新指针坐标后同步状态栏显示。
    // 参数 text 为坐标显示文本。
    canvas->coordinates = [this](const auto &text) { coords_->setText(text); };
    // 先接好画布回调。addTab() 可能触发当前标签切换，成功后由 Qt 管理画布生命周期。
    auto *page = canvas.get();
    // addTab 接管成功后再解除 unique_ptr，确保窗口与临时指针之间有明确的所有权交接。
    const int index = tabs_->addTab(page, ui::icon(ui::Glyph::Document), page->title);
    canvas.release();
    tabs_->setTabToolTip(index, page->path());
    tabs_->setCurrentIndex(index);
    remember(page->path());
    log("已打开   " + page->title);
    sync();
}

} // namespace agentcad
