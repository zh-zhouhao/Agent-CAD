#include "theme.h"
#include "icons.h"
#include <DockManager.h>
#include <IconProvider.h>
#include <QApplication>
#include <QProxyStyle>
#include <QStyleOption>

namespace agentcad::ui
{
namespace
{
class DesktopStyle final : public QProxyStyle
{
public:
    /// 创建应用桌面主题使用的 Qt 代理样式。
    DesktopStyle() : QProxyStyle("Fusion")
    {
    }

    /// 绘制指定基础控件元素，并对项目定制元素应用样式。
    /// @param type 需要绘制的元素类型。
    /// @param opt Qt 提供的状态和范围。
    /// @param painter 目标绘制器。
    /// @param widget 请求绘制的控件。
    void drawPrimitive(PrimitiveElement type, const QStyleOption *opt, QPainter *painter, const QWidget *widget) const override
    {
        if (type == PE_IndicatorTabClose)
        {
            icon(Glyph::Close).paint(painter, opt->rect);
            return;
        }
        QProxyStyle::drawPrimitive(type, opt, painter, widget);
    }

    /// 为项目定制的系统按钮选取图标，其余交回基础样式。
    /// @param type Qt 标准图标类型。
    /// @param opt Qt 样式选项。
    /// @param widget 请求图标的控件。
    QIcon standardIcon(StandardPixmap type, const QStyleOption *opt, const QWidget *widget) const override
    {
        if (type == SP_TitleBarCloseButton || type == SP_LineEditClearButton)
            return icon(Glyph::Close);
        return QProxyStyle::standardIcon(type, opt, widget);
    }
};
} // namespace

/// 在应用创建前启用 Qt 高 DPI 缩放和图标处理。
void enableHighDpi()
{
    QApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    QApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);
    QApplication::setHighDpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);
}

/// 为整个桌面应用设置主题、字体和颜色。
/// @param app 要配置的 Qt 应用。
void configureDesktop(QApplication &app)
{
    QApplication::setStyle(new DesktopStyle);
    app.setFont(QFont("Microsoft YaHei UI", 10));
    app.setWindowIcon(icon(Glyph::Brand));
    auto &icons = ads::CDockManager::iconProvider();
    icons.registerCustomIcon(ads::DockAreaCloseIcon, icon(Glyph::Close));
    icons.registerCustomIcon(ads::TabCloseIcon, icon(Glyph::Close));
    icons.registerCustomIcon(ads::DockAreaUndockIcon, icon(Glyph::Float));
    icons.registerCustomIcon(ads::DockAreaMenuIcon, icon(Glyph::Menu));

    // 浮动面板、插件对话框和菜单也使用相同的调色板。仅给主窗口设置 QSS 会遗漏独立窗口。
    QPalette colors;
    colors.setColor(QPalette::Window, QColor("#232d39"));
    colors.setColor(QPalette::WindowText, QColor("#d9e3ef"));
    colors.setColor(QPalette::Button, QColor("#303e4e"));
    colors.setColor(QPalette::ButtonText, QColor("#dbe5ef"));
    colors.setColor(QPalette::Base, QColor("#192330"));
    colors.setColor(QPalette::AlternateBase, QColor("#253240"));
    colors.setColor(QPalette::Text, QColor("#dce6f1"));
    colors.setColor(QPalette::PlaceholderText, QColor("#8fa2b9"));
    colors.setColor(QPalette::Highlight, QColor("#245987"));
    colors.setColor(QPalette::HighlightedText, Qt::white);
    colors.setColor(QPalette::ToolTipBase, QColor("#344454"));
    colors.setColor(QPalette::ToolTipText, Qt::white);
    colors.setColor(QPalette::Link, QColor("#6ac9ff"));
    for (auto role : {QPalette::WindowText, QPalette::ButtonText, QPalette::Text})
        colors.setColor(QPalette::Disabled, role, QColor("#738496"));
    app.setPalette(colors);
    app.setStyleSheet(R"qss(
QMainWindow, ads--CDockManager { background:#111923; }
QMenuBar { background:#1c2531; padding:2px 6px; border-bottom:1px solid #151e29; }
QMenuBar::item { background:transparent; padding:4px 10px; }
QMenu, QToolTip { background:#283545; border:1px solid #495c72; padding:5px; }
QMenu::item { padding:6px 32px 6px 26px; }
QMenu::item:selected, QMenuBar::item:selected { background:#395168; }
QMenu::separator { background:#465568; height:1px; margin:4px; }
QToolBar { background:#293544; border:0; border-bottom:1px solid #141c26; padding:5px 8px; spacing:2px; }
QToolBar::separator { width:1px; background:#465465; margin:6px 7px; }
QToolButton { border:1px solid transparent; border-radius:3px; padding:3px; background:transparent; }
QToolBar QToolButton { min-width:40px; padding:4px 5px; }
QToolButton:hover { background:#3a4d62; }
QToolButton:pressed { background:#1c4562; }
QToolButton:checked { background:#204d71; border:1px solid #4386bd; color:#f4fbff; }
QToolButton:checked:hover { background:#2b638e; }
QLabel#brand { color:#edf4ff; font-family:'Segoe UI'; font-size:15px; font-weight:600; padding:0 18px 1px 2px; }
QLabel#muted { color:#99adc3; }
QTabWidget#documents::pane { border:0; background:#18212d; }
QTabWidget#documents QTabBar { background:#1d2733; }
QTabWidget#documents QTabBar::tab { background:#222e3b; border-top:2px solid transparent; border-right:1px solid #131c26; padding:6px 10px; color:#acbed0; }
QTabWidget#documents QTabBar::tab:hover { background:#324456; }
QTabWidget#documents QTabBar::tab:selected { background:#344559; border-top:2px solid #5dbbff; color:#ffffff; }
QTabBar::close-button:hover { background:#536478; border-radius:2px; }
ads--CDockAreaWidget, ads--CDockWidget { background:#232d39; border:0; }
ads--CDockAreaTitleBar, ads--CDockAreaTabBar { background:#303d4d; border:0; }
ads--CDockAreaTitleBar { min-height:29px; }
ads--CDockWidgetTab { padding:0 6px; background:#293645; border:0; }
ads--CDockWidgetTab[activeTab="true"] { background:#354659; }
ads--CDockWidgetTab QLabel { color:#e7eef6; font-weight:600; padding:0 2px; background:transparent; }
ads--CDockAreaTitleBar QToolButton { margin:1px; padding:3px; border:none; }
ads--CDockAreaTitleBar QToolButton:hover { background:#52637a; }
QSplitter::handle { background:#111923; width:4px; height:4px; }
QSplitter::handle:hover { background:#4c9cdb; }
QDoubleSpinBox, QSpinBox { min-height:28px; }
QLineEdit, QComboBox { background:#182331; border:1px solid #3a4c60; padding:5px 7px; border-radius:3px; }
QLineEdit:focus, QComboBox:focus { border-color:#5cbaff; }
QComboBox QAbstractItemView { outline:none; border:1px solid #425369; selection-background-color:#285581; }
QListWidget, QTableWidget { background:#1e2936; alternate-background-color:#253240; border:1px solid #344355; outline:none; }
QListWidget::item { padding:4px 6px; }
QListWidget::item:hover, QTableWidget::item:hover { background:#30455b; }
QListWidget::item:selected, QTableWidget::item:selected { background:#24527b; color:white; }
QTableWidget::item { padding:0 5px; }
QHeaderView::section { background:#324254; padding:5px; border:1px solid #222e3d; }
QPushButton { background:#303e4e; border:1px solid #46576c; border-radius:3px; padding:5px 7px; }
QPushButton#insertBlock:enabled { background:#2265a1; border-color:#448dcc; color:white; padding:7px; }
QPushButton#insertBlock:hover:enabled { background:#2979b9; }
QPushButton:hover { border-color:#6b99bd; background:#3b5066; }
QPushButton:pressed { background:#1e486c; }
QPushButton:disabled { border-color:#344252; background:#273343; }
QPlainTextEdit { background:#192330; color:#becfe0; border:0; padding:3px 10px; }
QLineEdit#command { background:#253547; border:0; border-top:1px solid #35475b; padding:6px 8px; border-radius:0; }
QLineEdit#command:focus { border-top:1px solid #50b5ff; background:#293c50; }
QStatusBar { background:#202c3a; border-top:1px solid #111a24; }
QStatusBar::item { border:none; }
QStatusBar QLabel { color:#c1d2e5; padding:2px 10px; }
QStatusBar QToolButton { padding:2px 7px; margin:2px 0; }
QStatusBar QLabel#coordinates { font-family:Consolas,'Microsoft YaHei UI'; color:#cce6ff; }
QScrollBar:vertical { width:10px; margin:0; background:#1c2734; }
QScrollBar:horizontal { height:10px; margin:0; background:#1c2734; }
QScrollBar::handle { background:#506277; border-radius:3px; min-height:18px; min-width:18px; }
QScrollBar::handle:hover { background:#69829c; }
QScrollBar::add-line, QScrollBar::sub-line { width:0; height:0; }
QScrollBar::add-page, QScrollBar::sub-page { background:transparent; }
)qss");
}
} // namespace agentcad::ui
