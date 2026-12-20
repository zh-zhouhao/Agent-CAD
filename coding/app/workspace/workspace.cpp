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

namespace pythonoda
{
Workspace::Workspace(oda::Runtime &runtime, QString recoveryRoot) : runtime_(runtime)
{
    recoveryRoot_ =
        QDir(recoveryRoot.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/recovery" : recoveryRoot);
    auto *timer = new QTimer(this);
    timer->setInterval(5 * 60 * 1000);
    connect(timer, &QTimer::timeout, this, &Workspace::checkpoint);
    timer->start();
    resize(1360, 820);
    buildPanels();
    buildActions();
    sync();
#ifdef AGENT_OCCT
    log("Open CASCADE  ·  工程 .agcad  ·  支持打开和导出 STEP 三维实体");
#endif
    log("中键平移  ·  滚轮缩放  ·  Esc 取消  ·  F1 命令帮助");
}

Canvas *Workspace::current() const
{
    return static_cast<Canvas *>(tabs_->currentWidget());
}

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
    auto db = path.isEmpty() ? oda::Drawing::create(runtime_) : oda::Drawing::open(runtime_, path.toStdWString());
    auto canvas = std::make_unique<Canvas>(std::move(db), path.isEmpty() ? QString("未命名 %1").arg(++untitled_) : QFileInfo(path).fileName());
    attach(std::move(canvas));
}

void Workspace::attach(std::unique_ptr<Canvas> canvas)
{
    canvas->previewCurve = [page = canvas.get()](const oda::Edit &edit) { return page->session.drawing().previewCurve(edit); };
    canvas->setGuides(grid_->isChecked());
    canvas->setSnapping(snap_->isChecked());
    canvas->setOrtho(ortho_->isChecked());
    canvas->typeCommand = [this](const QString &text)
    {
        focusCommand();
        input_->insert(text);
    };
    canvas->note = [this](const auto &message) { log(message); };
    canvas->toolChanged = [this]
    {
        syncActions();
        // 进入绘图工具时即使版本不变，也必须使待确认的助手方案失效。
        if (assistantPanel_)
            assistantPanel_->sync();
    };
    canvas->changed = [this] { sync(); };
    canvas->coordinates = [this](const auto &text) { coords_->setText(text); };
    auto *page = canvas.get();
    const int index = tabs_->addTab(page, ui::icon(ui::Glyph::Document), page->title);
    canvas.release();
    tabs_->setTabToolTip(index, page->path());
    tabs_->setCurrentIndex(index);
    remember(page->path());
    log("已打开   " + page->title);
    sync();
}

} // namespace pythonoda
