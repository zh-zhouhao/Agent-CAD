#include "ui/icons.h"
#include "workspace/workspace.h"
#include <QAction>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

namespace agentcad
{
QWidget *Workspace::createConsole()
{
    auto *panel = new QWidget;
    panel->setMinimumSize(210, 62);
    auto *left = new QVBoxLayout(panel);
    left->setContentsMargins(0, 0, 0, 0);
    left->setSpacing(0);
    history_ = new QPlainTextEdit;
    history_->setReadOnly(true);
    history_->setAccessibleName("命令历史");
    history_->setMaximumBlockCount(300);
    history_->setMinimumHeight(28);
    left->addWidget(history_);
    input_ = new QLineEdit;
    input_->setObjectName("command");
    input_->setAccessibleName("命令输入");
    input_->installEventFilter(this);
    input_->addAction(ui::icon(ui::Glyph::Console), QLineEdit::LeadingPosition)->setEnabled(false);
    input_->setPlaceholderText("输入命令或坐标     ↑ ↓  历史记录     F1  帮助");
    left->addWidget(input_);
    connect(input_, &QLineEdit::returnPressed, this,
            [this]
            {
                const auto line = input_->text().trimmed();
                if (line.isEmpty() && current() && current()->tool() == Canvas::Tool::Polyline)
                    command(line);
                else if (!line.isEmpty())
                {
                    if (commands_.isEmpty() || commands_.last() != line)
                        commands_.append(line);
                    if (commands_.size() > 100)
                        commands_.removeFirst();
                    historyIndex_ = commands_.size();
                    draft_.clear();
                    input_->clear();
                    command(line);
                    focusCommand();
                }
            });
    return panel;
}

QWidget *Workspace::createLayers()
{
    auto *side = new QWidget;
    side->setObjectName("side");
    side->setMinimumSize(230, 175);
    auto *right = new QVBoxLayout(side);
    right->setContentsMargins(9, 9, 9, 9);
    right->setSpacing(6);
    layerFilter_ = new QLineEdit;
    layerFilter_->setObjectName("layerFilter");
    layerFilter_->setPlaceholderText("查找图层");
    layerFilter_->setAccessibleName("查找图层");
    layerFilter_->addAction(ui::icon(ui::Glyph::Search), QLineEdit::LeadingPosition)->setEnabled(false);
    layerFilter_->setClearButtonEnabled(true);
    right->addWidget(layerFilter_);
    connect(layerFilter_, &QLineEdit::textChanged, this, &Workspace::filterLayers);
    layers_ = new QListWidget;
    layers_->setObjectName("layers");
    layers_->setIconSize(QSize(16, 16));
    layers_->setUniformItemSizes(true);
    layers_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    layers_->setTextElideMode(Qt::ElideMiddle);
    right->addWidget(layers_, 2);
    auto *buttons = new QHBoxLayout;
    addLayer_ = new QPushButton("新建图层");
    assignLayer_ = new QPushButton("选集改层");
    assignLayer_->setToolTip("把所选实体移至当前绘制层");
    addLayer_->setIcon(ui::icon(ui::Glyph::Add));
    assignLayer_->setIcon(ui::icon(ui::Glyph::Assign));
    buttons->addWidget(addLayer_);
    buttons->addWidget(assignLayer_);
    right->addLayout(buttons);
    auto *flags = new QHBoxLayout;
    lockLayer_ = new QPushButton("锁定");
    lockLayer_->setObjectName("lockLayer");
    hideLayer_ = new QPushButton("隐藏");
    hideLayer_->setObjectName("hideLayer");
    flags->addWidget(lockLayer_);
    flags->addWidget(hideLayer_);
    right->addLayout(flags);
    auto toggle = [this](bool lock)
    {
        if (!current())
            return;
        const auto &session = current()->session;
        const auto &state = session.model().layers.at(session.layer());
        const auto op = lock ? (state.locked ? "LAYUNLOCK " : "LAYLOCK ") : (state.off ? "LAYON " : "LAYOFF ");
        command(op + QString::fromStdWString(session.layer()));
    };
    connect(lockLayer_, &QPushButton::clicked, this, [toggle] { toggle(true); });
    connect(hideLayer_, &QPushButton::clicked, this, [toggle] { toggle(false); });
    connect(addLayer_, &QPushButton::clicked, this,
            [this]
            {
                if (!current())
                    return;
                const auto name = QInputDialog::getText(this, "新建图层", "图层名称").trimmed();
                if (!name.isEmpty())
                    command("LAYER " + name);
            });
    connect(assignLayer_, &QPushButton::clicked, this,
            [this]
            {
                if (current())
                    command("CHPROP " + QString::fromStdWString(current()->session.layer()));
            });
    connect(layers_, &QListWidget::currentItemChanged, this,
            [this](QListWidgetItem *item)
            {
                if (current() && item)
                {
                    current()->session.chooseLayer(item->data(Qt::UserRole).toString().toStdWString());
                    syncLayerActions();
                }
            });
    return side;
}

QWidget *Workspace::createProperties()
{
    auto *panel = new QWidget;
    panel->setMinimumSize(230, 130);
    auto *right = new QVBoxLayout(panel);
    right->setContentsMargins(9, 6, 9, 9);
    right->setSpacing(6);
    selection_ = new QLabel;
    right->addWidget(selection_);
    properties_ = new QTableWidget(0, 2);
    properties_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    properties_->setSelectionMode(QAbstractItemView::NoSelection);
    properties_->verticalHeader()->hide();
    properties_->verticalHeader()->setDefaultSectionSize(28);
    properties_->horizontalHeader()->hide();
    properties_->setColumnWidth(0, 74);
    properties_->horizontalHeader()->setStretchLastSection(true);
    properties_->setShowGrid(false);
    properties_->setAlternatingRowColors(true);
    properties_->setObjectName("properties");
    properties_->setAccessibleName("图纸与选中对象的属性");
    connect(properties_, &QTableWidget::cellDoubleClicked, this,
            [this](int row, int)
            {
                const auto text = properties_->item(row, 1)->data(Qt::UserRole).toString();
                if (text.isEmpty())
                    return;
                if (text == "EDIT3D")
                {
                    command(text);
                    return;
                }
                input_->setText(text);
                focusCommand();
                const auto start = text.indexOf(' ') + 1;
                input_->setSelection(start, text.size() - start);
            });
    right->addWidget(properties_, 3);
    auto *help = new QLabel("双击绿色数值编辑属性");
    help->setObjectName("muted");
    right->addWidget(help);
    return panel;
}
} // namespace agentcad
