#include "view_bar.h"
#include "icons.h"
#include <QHBoxLayout>
#include <QMenu>
#include <QToolButton>

namespace agentcad::ui
{
ViewBar::ViewBar(QWidget *parent, const std::function<void(QString)> &dispatch) : QFrame(parent)
{
    setObjectName("viewBar");
    setStyleSheet(R"(
        QFrame#viewBar { background:#202e3e; border:1px solid #42556a; border-radius:6px; }
        QFrame#viewBar QToolButton { color:#cee0ee; padding:3px 6px; border-radius:4px; }
        QFrame#viewBar QToolButton:checked { color:white; background:#12668a; border:1px solid #3aa4c7; }
        QFrame#viewBar QToolButton:hover { background:#345774; }
        QFrame#viewBar QToolButton::menu-indicator { image:none; }
    )");
    auto *row = new QHBoxLayout(this);
    row->setContentsMargins(4, 4, 4, 4);
    row->setSpacing(3);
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
            connect(b, &QToolButton::clicked, this, [dispatch, command] { dispatch(command); });
        return b;
    };
    plan_ = button("mode2d", "二维绘图", "返回 XY 俯视线框，恢复二维取景", "MODE2D");
    space_ = button("mode3d", "三维建模", "恢复三维视角。拖动右上角立方体或 Alt + 左键旋转视角", "MODE3D");
    for (auto *b : {plan_, space_})
    {
        b->setCheckable(true);
        b->setAutoExclusive(true);
    }
    style_ = button("viewStyle", "显示", "更改三维显示样式", {});
    auto *menu = new QMenu(style_);
    auto style = [=](QString name, QString command) { menu->addAction(name, this, [dispatch, command] { dispatch(command); }); };
    style("实体着色", "SHADE");
    style("消隐", "HIDE");
    style("线框", "WIREFRAME");
    style_->setMenu(menu);
    style_->setPopupMode(QToolButton::InstantPopup);
    fit_ = button("fitScene", "全图", "显示全部对象 (F3)", "ZOOM_EXTENTS");
    fit_->setIcon(icon(Glyph::Zoom));
    move(10, 10);
}

void ViewBar::sync(bool spatial, bool shaded, bool hidden, int availableWidth)
{
    (spatial ? space_ : plan_)->setChecked(true);
    const bool compact = availableWidth < 290;
    plan_->setText(compact ? "2D" : "二维绘图");
    space_->setText(compact ? "3D" : "三维建模");
    style_->setVisible(spatial && availableWidth >= 215);
    style_->setText(shaded ? "着色 ▾" : hidden ? "消隐 ▾" : "线框 ▾");
    fit_->setVisible(availableWidth >= 180);
    adjustSize();
}
} // namespace agentcad::ui
