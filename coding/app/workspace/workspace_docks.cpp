#include "assistant/assistant_panel.h"
#include "scripting/python_console.h"
#include "ui/icons.h"
#include "workspace/workspace.h"
#include <DockAreaWidget.h>
#include <DockManager.h>
#include <DockSplitter.h>
#include <DockWidget.h>
#include <FloatingDockContainer.h>
#include <QAction>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QScreen>
#include <QStatusBar>
#include <QTabBar>
#include <QTabWidget>

namespace pythonoda
{
namespace
{
constexpr int layoutVersion = 1;
}

// 仅在生成默认布局时设置分栏尺寸。之后由 ADS 保持用户拖出的尺寸，画布吸收窗口的剩余空间。
class DesktopDocks final : public ads::CDockManager
{
public:
    using CDockManager::CDockManager;

    void sizeDefaultAreas(ads::CDockWidget *layers, ads::CDockWidget *console)
    {
        const int side = qBound(252, width() / 4, 316);
        const int bottom = qBound(115, height() / 5, 150);
        rootSplitter()->setSizes({width() - side, side});
        setSplitterSizes(layers->dockAreaWidget(), {height() * 45 / 100, height() * 55 / 100});
        setSplitterSizes(console->dockAreaWidget(), {height() - bottom, bottom});
    }
};

void Workspace::buildPanels()
{
    using Manager = ads::CDockManager;
    Manager::setConfigFlag(Manager::ActiveTabHasCloseButton, false);
    Manager::setConfigFlag(Manager::DockAreaCloseButtonClosesTab);
    Manager::setConfigFlag(Manager::DockAreaHideDisabledButtons);
    Manager::setConfigFlag(Manager::DockAreaDynamicTabsMenuButtonVisibility);
    Manager::setConfigFlag(Manager::OpaqueSplitterResize, false);
    Manager::setConfigFlag(Manager::XmlCompressionEnabled, false);
    docks_ = new DesktopDocks(this);
    docks_->setObjectName("desktopDocks");
    docks_->setStyleSheet({});
    docks_->resize(width(), height() - 130);
    auto dock = [&](const QString &id, const QString &title, QWidget *content)
    {
        auto *panel = new ads::CDockWidget(docks_, title);
        // objectName 是 ADS 的持久化键，必须独立于译名和图纸文件名。
        panel->setObjectName(id);
        panel->setWidget(content, ads::CDockWidget::ForceNoScrollArea);
        panel->setMinimumSizeHintMode(ads::CDockWidget::MinimumSizeHintFromContentMinimumSize);
        return panel;
    };

    tabs_ = new QTabWidget;
    tabs_->setObjectName("documents");
    tabs_->setDocumentMode(true);
    tabs_->setElideMode(Qt::ElideMiddle);
    tabs_->setTabsClosable(true);
    tabs_->setMovable(true);
    tabs_->tabBar()->setDrawBase(false);
    tabs_->setMinimumSize(250, 210);
    auto *documents = dock("cad.documents", "图纸", tabs_);
    // 文档只经 closeTab / confirmClose 关闭，面板菜单不能绕过未保存提示。
    documents->setFeatures(ads::CDockWidget::NoDockWidgetFeatures);
    auto *center = docks_->setCentralWidget(documents);
    center->setAllowedAreas(ads::OuterDockAreas);
    layersDock_ = dock("cad.layers", "图层", createLayers());
    propertiesDock_ = dock("cad.properties", "属性", createProperties());
    consoleDock_ = dock("cad.console", "命令行", createConsole());
    layersDock_->setIcon(ui::icon(ui::Glyph::Layers));
    propertiesDock_->setIcon(ui::icon(ui::Glyph::Properties));
    consoleDock_->setIcon(ui::icon(ui::Glyph::Console));
    auto *right = docks_->addDockWidget(ads::RightDockWidgetArea, layersDock_);
    docks_->addDockWidget(ads::BottomDockWidgetArea, propertiesDock_, right);
    docks_->addDockWidget(ads::BottomDockWidgetArea, consoleDock_, center);
    docks_->sizeDefaultAreas(layersDock_, consoleDock_);
    defaultLayout_ = saveDockLayout();

    coords_ = new QLabel("X  —     Y  —");
    coords_->setObjectName("coordinates");
    coords_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    summary_ = new QLabel;
    summary_->setTextFormat(Qt::PlainText);
    statusBar()->addWidget(coords_, 1);
    statusBar()->addPermanentWidget(summary_);
    connect(tabs_, &QTabWidget::currentChanged, this,
            [this]
            {
                // 不能把上一张图尚未确认的属性修改提交给下一张图的选集。
                input_->clear();
                historyIndex_ = commands_.size();
                layerFilter_->clear();
                coords_->setText("X  —     Y  —");
                sync();
            });
    connect(tabs_, &QTabWidget::tabCloseRequested, this, &Workspace::closeTab);
}

void Workspace::showEvent(QShowEvent *event)
{
    QMainWindow::showEvent(event);
    if (initialDockSizing_)
    {
        initialDockSizing_ = false;
        docks_->sizeDefaultAreas(layersDock_, consoleDock_);
    }
}

void Workspace::focusCommand()
{
    // 键盘输入、属性双击和 MOVE 共用入口。命令面板关闭、浮动或位于其他标签后面时也能输入。
    if (consoleDock_->isClosed())
        consoleDock_->toggleView(true);
    consoleDock_->raise();
    input_->setFocus(Qt::ShortcutFocusReason);
}

void Workspace::createAssistantDock()
{
    if (assistantDock_)
        return;
    assistantPanel_ = new AssistantPanel(*this, preferences_);
    assistantDock_ = new ads::CDockWidget(docks_, "AI 助手");
    assistantDock_->setObjectName("cad.assistant");
    assistantDock_->setIcon(ui::icon(ui::Glyph::Assistant));
    assistantDock_->setWidget(assistantPanel_, ads::CDockWidget::ForceNoScrollArea);
    assistantDock_->setMinimumSizeHintMode(ads::CDockWidget::MinimumSizeHintFromContentMinimumSize);
    auto *floating = docks_->addDockWidgetFloating(assistantDock_);
    const auto area = screen()->availableGeometry().adjusted(12, 40, -12, -12);
    const auto size = QSize(490, 730).boundedTo(area.size());
    floating->resize(size);
    floating->move(area.right() - size.width(), area.center().y() - size.height() / 2);
    connect(assistantDock_, &ads::CDockWidget::viewToggled, this,
            [this](bool visible)
            {
                if (!visible)
                    assistantPanel_->cancel();
            });
}

void Workspace::focusAssistant()
{
    createAssistantDock();
    assistantDock_->toggleView(true);
    assistantDock_->setAsCurrentTab();
    assistantDock_->raise();
    if (auto *frame = assistantDock_->floatingDockContainer())
    {
        if (frame->isMinimized())
            frame->showNormal();
        frame->raise();
        frame->activateWindow();
    }
    assistantPanel_->focusTask();
}

void Workspace::createPythonDock()
{
    if (pythonDock_)
        return;
    // 首次使用时单独浮动，不改变旧版工作区或把 Python 输入塞进 CAD 命令面板。
    pythonConsole_ = new PythonConsole(scripts);
    pythonConsole_->bind(current());
    pythonDock_ = new ads::CDockWidget(docks_, "Python 控制台");
    pythonDock_->setObjectName("cad.python");
    pythonDock_->setIcon(ui::icon(ui::Glyph::PythonConsole));
    pythonDock_->setWidget(pythonConsole_, ads::CDockWidget::ForceNoScrollArea);
    pythonDock_->setMinimumSizeHintMode(ads::CDockWidget::MinimumSizeHintFromContentMinimumSize);
    auto *floating = docks_->addDockWidgetFloating(pythonDock_);
    const auto area = screen()->availableGeometry().adjusted(12, 40, -12, -12);
    const auto size = QSize(660, 560).boundedTo(area.size());
    const auto origin = mapToGlobal(QPoint(width() - size.width() - 24, 95));
    floating->resize(size);
    floating->move(qBound(area.left(), origin.x(), area.right() + 1 - size.width()),
                   qBound(area.top(), origin.y(), area.bottom() + 1 - size.height()));
}

void Workspace::focusPythonConsole()
{
    createPythonDock();
    pythonDock_->toggleView(true);
    pythonDock_->setAsCurrentTab();
    pythonDock_->raise();
    if (auto *floating = pythonDock_->floatingDockContainer())
    {
        if (floating->isMinimized())
            floating->showNormal();
        floating->raise();
        floating->activateWindow();
    }
    pythonConsole_->focusInput();
}

void Workspace::addPanelMenu(QMenu *view)
{
    view->addSeparator();
    for (auto *dock : {layersDock_, propertiesDock_, consoleDock_})
        view->addAction(dock->toggleViewAction());
    auto *focus = view->addAction("转到命令行");
    focus->setShortcut(QKeySequence("Ctrl+9"));
    connect(focus, &QAction::triggered, this, &Workspace::focusCommand);
    view->addSeparator();
    auto *reset = view->addAction("重置工作区布局");
    reset->setIcon(ui::icon(ui::Glyph::Layout));
    reset->setObjectName("resetLayout");
    connect(reset, &QAction::triggered, this, &Workspace::resetDockLayout);
}

QByteArray Workspace::saveDockLayout() const
{
    return docks_->saveState(layoutVersion);
}

bool Workspace::restoreDockLayout(const QByteArray &state)
{
    // 损坏或不兼容的布局不应影响工程文件、最近文件和捕捉偏好。
    const bool validHeader = state.size() <= 256 * 1024 && state.startsWith("<?xml");
    // ADS 恢复前要求所有已保存的面板都已注册。布局里只保留位置和可见性，不存储脚本。
    if (validHeader && state.contains("cad.assistant"))
        createAssistantDock();
    if (validHeader && state.contains("cad.python"))
        createPythonDock();
    if (validHeader && docks_->restoreState(state, layoutVersion) && docks_->centralWidget()->dockAreaWidget() &&
        !docks_->centralWidget()->isClosed())
    {
        initialDockSizing_ = false;
        return true;
    }
    resetDockLayout();
    return false;
}

void Workspace::resetDockLayout()
{
    if (docks_->restoreState(defaultLayout_, layoutVersion))
        docks_->sizeDefaultAreas(layersDock_, consoleDock_);
    else
        log("无法重置工作区，请从视图菜单重新打开所需面板");
}
} // namespace pythonoda
