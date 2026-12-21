#include "view_bar.h"
#include "icons.h"
#include <QHBoxLayout>
#include <QMenu>
#include <QToolButton>

namespace agentcad::ui
{
/// 构建画布上的视图模式、显示样式和全图操作栏。
/// @param parent 承载视图栏的画布。
/// @param dispatch 向画布转发命令的回调。
ViewBar::ViewBar(QWidget *parent, const std::function<void(QString)> &dispatch) : QFrame(parent)
{
    setObjectName("viewBar");
    setStyleSheet(R"(
        QFrame#viewBar { background:#202e3e; border:1px solid #42556a; border-radius:6px; }
        QFrame#viewBar QToolButton { color:#cee0ee; padding:3px 6px; border-radius:4px; }
        QFrame#viewBar QToolButton:checked { color:white; background:#12668a; border:1px solid #3aa4c7; }
        QFrame#viewBar QToolButton:hover { background:#345774; }
        QFrame#viewBar QToolButton#restoreObjects { color:#ffda88; background:#483d2b; }
        QFrame#viewBar QToolButton#restoreObjects:hover { background:#685130; }
        QFrame#viewBar QToolButton::menu-indicator { image:none; }
    )");
    auto *row = new QHBoxLayout(this);
    row->setContentsMargins(4, 4, 4, 4);
    row->setSpacing(3);
    // 在视图栏创建按钮，并为指定了命令的按钮接入分发入口。
    // 参数 name 为按钮对象名，text 为显示文字，tip 为悬停提示，command 为要分发的命令，可留空。
    auto button = [&](QString name, QString text, QString tip, QString command)
    {
        auto *b = new QToolButton(this);
        b->setObjectName(name);
        b->setText(text);
        b->setToolTip(tip);
        b->setAccessibleName(text);
        b->setFocusPolicy(Qt::NoFocus);
        b->setCursor(Qt::PointingHandCursor);
        b->setFixedHeight(27);
        row->addWidget(b);
        if (!command.isEmpty())
            // 点击视图按钮时分发该按钮注册的命令。
            connect(b, &QToolButton::clicked, this, [dispatch, command] { dispatch(command); });
        return b;
    };
    plan_ = button("mode2d", "二维绘图", "返回 XY 俯视线框，恢复二维取景", "MODE2D");
    space_ = button("mode3d", "三维建模", "恢复三维视角。在画布内右键拖动旋转，中键平移，滚轮缩放", "MODE3D");
    for (auto *b : {plan_, space_})
    {
        b->setCheckable(true);
        b->setAutoExclusive(true);
    }
    style_ = button("viewStyle", "显示", "更改三维显示样式", {});
    auto *menu = new QMenu(style_);
    // 在视图样式菜单中添加命令入口。
    // 参数 name 为菜单项文字，command 为选中后分发的命令。
    // 选择视图样式菜单项时分发注册的命令。
    auto style = [=](QString name, QString command) { menu->addAction(name, this, [dispatch, command] { dispatch(command); }); };
    style("实体着色", "SHADE");
    style("消隐", "HIDE");
    style("线框", "WIREFRAME");
    style_->setMenu(menu);
    style_->setPopupMode(QToolButton::InstantPopup);
    fit_ = button("fitScene", "全图", "缩放到全部可见对象 (F3)，聚焦选集 (Shift+F3)", "ZOOM_EXTENTS");
    fit_->setIcon(icon(Glyph::Zoom));
    restore_ = button("restoreObjects", "恢复显示", "取消本视图的隔离和临时隐藏，保留图层设置", "SHOWALL");
    move(10, 10);
}

/// 按工作模式、渲染样式及可用宽度更新视图栏。
/// @param spatial 是否处于三维模式。
/// @param shaded 是否为实体着色。
/// @param hidden 是否为消隐模式。
/// @param availableWidth 可用于视图栏的逻辑像素宽度。
void ViewBar::sync(bool spatial, bool shaded, bool hidden, bool filtered, int availableWidth)
{
    (spatial ? space_ : plan_)->setChecked(true);
    restore_->setVisible(filtered);
    if (filtered)
        availableWidth -= restore_->sizeHint().width() + layout()->spacing();
    const bool compact = availableWidth < 290;
    plan_->setText(compact ? "2D" : "二维绘图");
    space_->setText(compact ? "3D" : "三维建模");
    style_->setVisible(spatial && availableWidth >= 215);
    style_->setText(shaded ? "着色 ▾" : hidden ? "消隐 ▾" : "线框 ▾");
    fit_->setVisible(availableWidth >= 180);
    adjustSize();
}
} // namespace agentcad::ui
