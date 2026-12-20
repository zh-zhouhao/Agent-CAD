#include "workspace.h"
#include <QAction>
#include <QCloseEvent>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QHeaderView>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTabWidget>
#include <QTableWidget>
#include <QTimer>
#include <QToolBar>
#include <QVBoxLayout>
#include <cmath>

namespace pythonoda
{
namespace
{
QString formatPoint(Point3d p)
{
    return QString("%1, %2, %3").arg(p.x, 0, 'g', 9).arg(p.y, 0, 'g', 9).arg(p.z, 0, 'g', 9);
}

QString displayName(const std::wstring &value)
{
    return QString::fromStdWString(value);
}
} // namespace

Workspace::Workspace(oda::Runtime &runtime, QString recoveryRoot) : runtime_(runtime)
{
    recoveryRoot_ =
        QDir(recoveryRoot.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/recovery" : recoveryRoot);
    setWindowTitle("PythonOda   ·   DWG 工作区   /   本机评估版");
    resize(1280, 820);
    setStyleSheet(R"(
        QMainWindow, QWidget#side { background:#f5f7fa; color:#17293c; }
        QToolBar { background:#ffffff; border-bottom:1px solid #dce2e9; spacing:5px; padding:7px; }
        QToolButton { padding:7px 10px; color:#263a51; border-radius:4px; }
        QToolButton:hover { background:#e3edf5; }
        QToolButton:checked { background:#d4efee; color:#075962; }
        QToolButton:pressed { background:#c9e6ef; }
        QLabel#brand { font-size:17px; color:#006d79; font-weight:700; padding:0 14px 0 8px; }
        QTabWidget::pane { border:0; }
        QTabBar::tab { padding:8px 14px; background:#dce3eb; color:#425269; }
        QTabBar::tab:selected { border-top:3px solid #008888; background:#e6f4f5; color:#0c404c; }
        QLineEdit, QListWidget, QTableWidget { background:white; border:1px solid #d9e1e9; padding:5px; color:#25384c; }
        QListWidget::item { padding:6px; }
        QListWidget::item:selected { background:#d4efee; color:#075962; }
        QPushButton { padding:7px; border-radius:4px; border:1px solid #c7d4de; background:white; color:#184054; }
        QPushButton:hover { background:#def1f1; }
        QPlainTextEdit { background:#202d3d; color:#b9ccda; border:0; padding:5px; }
        QLineEdit#command { border:0; border-left:4px solid #19a5a1; padding:10px; }
        QStatusBar { background:#103443; color:#e0f4f7; }
        QStatusBar QLabel {color:#e0f4f7; padding:3px 12px;}
        QSplitter::handle { background:#dce3eb; }
    )");
    auto *bar = addToolBar("绘图");
    bar->setMovable(false);
    auto *brand = new QLabel("PythonOda");
    brand->setObjectName("brand");
    bar->addWidget(brand);
    auto action = [&](QString label, const QKeySequence &key, auto handler)
    {
        auto *a = bar->addAction(label);
        a->setShortcut(key);
        connect(a, &QAction::triggered, this,
                [this, handler]
                {
                    try
                    {
                        handler();
                    }
                    catch (const std::exception &e)
                    {
                        log(QString::fromUtf8(e.what()));
                    }
                });
    };
    action("新建", QKeySequence::New, [this] { addDrawing(); });
    action("打开", QKeySequence::Open, [this] { open(); });
    auto *files = menuBar()->addMenu("文件(&F)");
    auto saveAction = [&](const QString &text, SaveMode mode, const QKeySequence &keys)
    {
        auto *a = files->addAction(text);
        a->setShortcut(keys);
        connect(a, &QAction::triggered, this,
                [this, mode]
                {
                    if (current())
                        save(*current(), mode);
                });
        return a;
    };
    bar->addAction(saveAction("保存", SaveMode::Save, QKeySequence::Save));
    saveAction("另存为…", SaveMode::SaveAs, QKeySequence::SaveAs);
    bar->addAction(saveAction("保存副本", SaveMode::Copy, {}));
    files->addSeparator();
    connect(files->addAction("立即创建恢复副本"), &QAction::triggered, this, &Workspace::checkpoint);
    connect(files->addAction("检查未恢复图纸…"), &QAction::triggered, this,
            [this]
            {
                if (RecoverySlot::pending(recoveryRoot_).isEmpty())
                    log("没有待恢复的图纸");
                else
                    offerRecovery();
            });
    auto *timer = new QTimer(this);
    timer->setInterval(5 * 60 * 1000);
    connect(timer, &QTimer::timeout, this, &Workspace::checkpoint);
    timer->start();
    bar->addSeparator();
    action("撤销", QKeySequence::Undo, [this] { command("UNDO"); });
    action("重做", QKeySequence::Redo, [this] { command("REDO"); });
    bar->addSeparator();
    action("选择", {},
           [this]
           {
               if (current())
                   current()->activate(Canvas::Tool::Select);
           });
    action("直线", {},
           [this]
           {
               if (current())
                   current()->activate(Canvas::Tool::Line);
           });
    action("圆", {},
           [this]
           {
               if (current())
                   current()->activate(Canvas::Tool::Circle);
           });
    action("移动", {},
           [this]
           {
               if (current())
               {
                   input_->setText("MOVE ");
                   input_->setFocus();
                   input_->setCursorPosition(5);
                   log("输入平移量，例如 MOVE 10,-5");
               }
           });
    action("删除", {}, [this] { command("ERASE"); });
    snap_ = bar->addAction("捕捉");
    snap_->setCheckable(true);
    snap_->setChecked(true);
    snap_->setShortcut(Qt::Key_F9);
    snap_->setToolTip("捕捉直线端点和圆心 (F9)");
    connect(snap_, &QAction::toggled, this,
            [this](bool enabled)
            {
                for (int i = 0; i < tabs_->count(); ++i)
                    static_cast<Canvas *>(tabs_->widget(i))->setSnapping(enabled);
                log(enabled ? "已开启端点和圆心捕捉" : "已关闭对象捕捉");
            });
    action("全图", Qt::Key_F3, [this] { command("ZOOM_EXTENTS"); });
    bar->addSeparator();
    if (scripts.available())
    {
        action("运行脚本", {},
               [this]
               {
                   if (!current())
                       return;
                   const auto file = QFileDialog::getOpenFileName(this, "仅运行可信的本地脚本", {}, "Python (*.py)");
                   if (file.isEmpty())
                       return;
                   current()->cancelPreview();
                   const auto output = scripts.execute(*current(), "script", file);
                   log(output.isEmpty() ? "脚本执行完成" : output);
               });
        action("插件", {}, [this] { managePlugins(); });
        bar->addSeparator();
    }
    action("帮助", Qt::Key_F1,
           [this]
           {
               QMessageBox::information(
                   this, "命令与操作",
                   "LINE 0,0 120,0    绘制直线\nCIRCLE 60,30 12    绘制圆\nLAYER 轮廓    建层并设为绘制目标\nCHPROP 轮廓    批量改层\n"
                   "F9 端点与圆心捕捉，输入 LINE 或 CIRCLE 可逐点输入，↑ ↓ 查看历史。\n"
                   "MOVE 10,-5    按偏移量移动选集\nERASE    删除选集\n"
                   "UNDO / REDO    撤销与重做\nZOOM_EXTENTS    全图\n\n中键平移，滚轮缩放，Shift 加选，Ctrl 移除，Esc 取消。\n"
                   "Ctrl+S 保存工作图，Ctrl+Shift+S 另存为。外部原图受保护。保存副本保留当前路径与修改标记。\n\nThis application incorporates Open "
                   "Design Alliance software pursuant to a license agreement with "
                   "Open Design Alliance.\nOpen Design Alliance Copyright (C) 2002-2026 by Open Design Alliance. All rights reserved.");
           });

    auto *split = new QSplitter;
    setCentralWidget(split);
    auto *drawingPane = new QWidget;
    auto *left = new QVBoxLayout(drawingPane);
    left->setContentsMargins(0, 0, 0, 0);
    left->setSpacing(1);
    tabs_ = new QTabWidget;
    tabs_->setDocumentMode(true);
    tabs_->setTabsClosable(true);
    tabs_->setMovable(true);
    left->addWidget(tabs_, 1);
    history_ = new QPlainTextEdit;
    history_->setReadOnly(true);
    history_->setMaximumBlockCount(300);
    history_->setFixedHeight(79);
    left->addWidget(history_);
    input_ = new QLineEdit;
    input_->setObjectName("command");
    input_->installEventFilter(this);
    input_->setPlaceholderText("输入命令    LINE 0,0 120,0      CIRCLE 60,30 12      F1 查看帮助");
    left->addWidget(input_);
    connect(input_, &QLineEdit::returnPressed, this,
            [this]
            {
                const auto line = input_->text().trimmed();
                if (!line.isEmpty())
                {
                    if (commands_.isEmpty() || commands_.last() != line)
                        commands_.append(line);
                    if (commands_.size() > 100)
                        commands_.removeFirst();
                    historyIndex_ = commands_.size();
                    draft_.clear();
                    input_->clear();
                    command(line);
                    input_->setFocus();
                }
            });
    connect(tabs_, &QTabWidget::currentChanged, this, [this] { sync(); });
    connect(tabs_, &QTabWidget::tabCloseRequested, this, &Workspace::closeTab);
    split->addWidget(drawingPane);

    auto *side = new QWidget;
    side->setObjectName("side");
    side->setMinimumWidth(230);
    auto *right = new QVBoxLayout(side);
    right->setContentsMargins(14, 16, 14, 14);
    right->setSpacing(10);
    right->addWidget(new QLabel("<b>绘制图层</b>"));
    layerFilter_ = new QLineEdit;
    layerFilter_->setObjectName("layerFilter");
    layerFilter_->setPlaceholderText("查找图层");
    layerFilter_->setClearButtonEnabled(true);
    right->addWidget(layerFilter_);
    connect(layerFilter_, &QLineEdit::textChanged, this, &Workspace::filterLayers);
    layers_ = new QListWidget;
    right->addWidget(layers_, 2);
    auto *buttons = new QHBoxLayout;
    auto *add = new QPushButton("新建图层");
    auto *assign = new QPushButton("选集改到此层");
    buttons->addWidget(add);
    buttons->addWidget(assign);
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
        command(op + displayName(session.layer()));
    };
    connect(lockLayer_, &QPushButton::clicked, this, [toggle] { toggle(true); });
    connect(hideLayer_, &QPushButton::clicked, this, [toggle] { toggle(false); });
    connect(add, &QPushButton::clicked, this,
            [this]
            {
                if (!current())
                    return;
                const auto name = QInputDialog::getText(this, "新建图层", "图层名称").trimmed();
                if (!name.isEmpty())
                    command("LAYER " + name);
            });
    connect(assign, &QPushButton::clicked, this,
            [this]
            {
                if (current())
                    command("CHPROP " + displayName(current()->session.layer()));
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
    right->addSpacing(8);
    selection_ = new QLabel;
    right->addWidget(selection_);
    properties_ = new QTableWidget(0, 2);
    properties_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    properties_->setSelectionMode(QAbstractItemView::NoSelection);
    properties_->verticalHeader()->hide();
    properties_->horizontalHeader()->hide();
    properties_->setColumnWidth(0, 74);
    properties_->horizontalHeader()->setStretchLastSection(true);
    properties_->setShowGrid(false);
    properties_->setAlternatingRowColors(true);
    properties_->setObjectName("properties");
    connect(properties_, &QTableWidget::cellDoubleClicked, this,
            [this](int row, int)
            {
                const auto text = properties_->item(row, 1)->data(Qt::UserRole).toString();
                if (text.isEmpty())
                    return;
                input_->setText(text);
                input_->setFocus();
                const auto start = text.indexOf(' ') + 1;
                input_->setSelection(start, text.size() - start);
            });
    right->addWidget(properties_, 3);
    right->addWidget(new QLabel("双击绿色属性，在命令栏修改并回车"));
    split->addWidget(side);
    split->setStretchFactor(0, 1);
    split->setChildrenCollapsible(false);
    split->setSizes({975, 305});
    coords_ = new QLabel("X  —     Y  —");
    summary_ = new QLabel;
    statusBar()->addWidget(coords_);
    statusBar()->addPermanentWidget(summary_);
    log("模型空间    中键平移 · 滚轮缩放 · Esc 取消 · F1 帮助");
}

Canvas *Workspace::current() const
{
    return static_cast<Canvas *>(tabs_->currentWidget());
}

void Workspace::log(const QString &text)
{
    history_->appendPlainText(text);
}

void Workspace::addDrawing(const QString &path)
{
    // 先获得完整文档和视图，再切换标签。打开失败时保留前一张图。
    auto db = path.isEmpty() ? oda::Drawing::create(runtime_) : oda::Drawing::open(runtime_, path.toStdWString());
    auto canvas = std::make_unique<Canvas>(std::move(db), path.isEmpty() ? QString("未命名 %1").arg(++untitled_) : QFileInfo(path).fileName());
    attach(std::move(canvas));
}

void Workspace::attach(std::unique_ptr<Canvas> canvas)
{
    canvas->setSnapping(snap_->isChecked());
    canvas->typeCommand = [this](const QString &text)
    {
        input_->setFocus();
        input_->insert(text);
    };
    canvas->note = [this](const auto &message) { log(message); };
    canvas->changed = [this] { sync(); };
    canvas->coordinates = [this](const auto &text) { coords_->setText(text); };
    auto *page = canvas.get();
    const int index = tabs_->addTab(page, page->title);
    canvas.release();
    tabs_->setTabToolTip(index, page->path());
    tabs_->setCurrentIndex(index);
    log("已打开   " + page->title);
    sync();
}

void Workspace::filterLayers()
{
    const auto filter = layerFilter_->text().trimmed();
    for (int i = 0; i < layers_->count(); ++i)
    {
        auto *row = layers_->item(i);
        row->setHidden(!row->data(Qt::UserRole).toString().contains(filter, Qt::CaseInsensitive));
    }
    syncLayerActions();
}

void Workspace::syncLayerActions()
{
    const auto *row = layers_->currentItem();
    const bool active = current() && row && !row->isHidden();
    lockLayer_->setEnabled(active);
    hideLayer_->setEnabled(active);
    if (!active)
        return;
    const auto &s = current()->session;
    const auto &state = s.model().layers.at(s.layer());
    lockLayer_->setText(state.locked ? "解锁" : "锁定");
    hideLayer_->setText(state.frozen ? "已冻结" : state.off ? "显示" : "隐藏");
    hideLayer_->setEnabled(!state.frozen);
}

void Workspace::sync()
{
    const QSignalBlocker block(layers_);
    layers_->clear();
    properties_->setRowCount(0);
    selection_->clear();
    summary_->clear();
    syncLayerActions();
    auto *page = current();
    if (!page)
        return;
    const auto &session = page->session;
    const auto &model = session.model();
    tabs_->setTabText(tabs_->currentIndex(), page->title + (session.modified() ? " *" : ""));
    for (const auto &[name, state] : model.layers)
    {
        auto *row =
            new QListWidgetItem(displayName(name) + (state.locked ? "   · 锁定" : "") + (state.off || state.frozen ? "   · 隐藏" : ""), layers_);
        row->setData(Qt::UserRole, displayName(name));
        if (name == session.layer())
            layers_->setCurrentItem(row);
    }
    filterLayers();
    summary_->setText(QString("模型空间     %1     实体 %2     图层 %3     绘制层 %4")
                          .arg(model.insertionUnits == 4 ? "毫米" : "图纸单位")
                          .arg(model.entities.size())
                          .arg(model.layers.size())
                          .arg(displayName(session.layer())));
    selection_->setText(QString("<b>属性</b>    已选择 %1 个对象").arg(session.selection().size()));
    auto entry = [&](const QString &label, const QString &value, const QString &edit = {})
    {
        const int row = properties_->rowCount();
        properties_->insertRow(row);
        properties_->setItem(row, 0, new QTableWidgetItem(label));
        auto *cell = new QTableWidgetItem(value);
        properties_->setItem(row, 1, cell);
        if (!edit.isEmpty())
        {
            cell->setData(Qt::UserRole, edit);
            cell->setForeground(QColor("#00786b"));
            cell->setToolTip("双击编辑，按 Esc 取消");
        }
    };
    if (session.selection().size() != 1)
    {
        entry("文档", page->title);
        entry("状态", session.modified() ? "有未保存修改" : page->path().isEmpty() ? "新图" : "无未保存修改");
        entry("保存", session.drawing().hasWorkingFile() ? "工作图 · 自动备份" : "另存为新图");
        return;
    }
    const auto id = *session.selection().begin();
    const auto &item = model.entities.at(id);
    const bool writable = item.planar() && !model.layers.at(item.layer).locked;
    auto editPoint = [&](const QString &op, Point3d p)
    { return writable ? op + " " + QString::number(p.x, 'g', 17) + "," + QString::number(p.y, 'g', 17) : QString(); };
    entry("类型", displayName(item.type));
    entry("句柄", QString::number(id, 16).toUpper());
    entry("图层", displayName(item.layer));
    if (const auto *line = std::get_if<Line>(&item.geometry))
    {
        entry("起点", formatPoint(line->start), editPoint("STARTPOINT", line->start));
        entry("终点", formatPoint(line->end), editPoint("ENDPOINT", line->end));
        entry("长度", QString::number(std::hypot(line->end.x - line->start.x, line->end.y - line->start.y, line->end.z - line->start.z), 'g', 10));
    }
    if (const auto *circle = std::get_if<Circle>(&item.geometry))
    {
        entry("圆心", formatPoint(circle->center), editPoint("CENTER", circle->center));
        entry("半径", QString::number(circle->radius, 'g', 10), writable ? "RADIUS " + QString::number(circle->radius, 'g', 17) : QString());
        entry("直径", QString::number(circle->radius * 2, 'g', 10));
        const auto n = circle->normal;
        entry("法向", formatPoint({n.x, n.y, n.z}));
    }
}

bool Workspace::eventFilter(QObject *object, QEvent *event)
{
    if (object == input_ && event->type() == QEvent::KeyPress)
    {
        const auto key = static_cast<QKeyEvent *>(event)->key();
        if (key == Qt::Key_Escape)
        {
            input_->clear();
            historyIndex_ = commands_.size();
            if (current())
                current()->activate(Canvas::Tool::Select);
            return true;
        }
        if ((key == Qt::Key_Up || key == Qt::Key_Down) && !commands_.isEmpty())
        {
            if (historyIndex_ == commands_.size())
                draft_ = input_->text();
            historyIndex_ = qBound(0, historyIndex_ + (key == Qt::Key_Up ? -1 : 1), commands_.size());
            input_->setText(historyIndex_ == commands_.size() ? draft_ : commands_.at(historyIndex_));
            return true;
        }
    }
    return QMainWindow::eventFilter(object, event);
}

void Workspace::command(const QString &line)
{
    if (!current())
    {
        log("请先新建或打开图纸");
        return;
    }
    try
    {
        if (scripts.registered(line))
        {
            current()->cancelPreview();
            const auto output = scripts.execute(*current(), "command", line.trimmed().toUpper());
            if (!output.isEmpty())
                log(output);
        }
        else
            current()->execute(line);
        log(">  " + line);
    }
    catch (const std::exception &e)
    {
        log(QString::fromUtf8(e.what()));
    }
}

void Workspace::discardRecovery(Canvas &canvas)
{
    if (!canvas.recovery)
        return;
    if (canvas.recovery->discard())
        canvas.recovery.reset();
    else
        log("部分恢复文件未能清理    " + canvas.title);
}

void Workspace::checkpoint()
{
    for (int i = 0; i < tabs_->count(); ++i)
    {
        auto &canvas = *static_cast<Canvas *>(tabs_->widget(i));
        if (canvas.session.busy())
            continue;
        if (!canvas.session.modified())
        {
            discardRecovery(canvas);
            continue;
        }
        try
        {
            if (!canvas.recovery)
                canvas.recovery = RecoverySlot::acquire(recoveryRoot_);
            if (!canvas.recovery)
                throw std::runtime_error("恢复目录正被使用");
            if (canvas.recovery->checkpoint(canvas.session, canvas.title))
                log(QTime::currentTime().toString("HH:mm:ss") + "    恢复副本已校验    " + canvas.title);
        }
        catch (const std::exception &e)
        {
            log("恢复副本失败    " + canvas.title + "    " + QString::fromUtf8(e.what()));
            statusBar()->showMessage("恢复副本失败，请尽快手动保存图纸", 15000);
        }
    }
}

void Workspace::restore(const QString &key)
{
    auto slot = RecoverySlot::acquire(recoveryRoot_, key);
    if (!slot)
        throw std::runtime_error("图纸正在另一工作区中恢复");
    const auto record = slot->entry();
    for (const auto &path : record.generations)
    {
        std::unique_ptr<oda::Drawing> db;
        try
        {
            db = oda::Drawing::recover(runtime_, path.toStdWString());
        }
        catch (const std::exception &e)
        {
            log("无法读取恢复版本 " + QFileInfo(path).fileName() + "    " + QString::fromUtf8(e.what()));
            continue;
        }
        auto canvas = std::make_unique<Canvas>(std::move(db), record.name + " (已恢复)", true);
        canvas->recovery = std::move(slot);
        attach(std::move(canvas));
        log("已恢复至 " + QFileInfo(path).lastModified().toString("yyyy-MM-dd HH:mm:ss") + "，请核对后另存为新工作图");
        return;
    }
    throw std::runtime_error("未找到可读的恢复版本，已保留原有恢复文件");
}

void Workspace::offerRecovery()
{
    for (const auto &record : RecoverySlot::pending(recoveryRoot_))
    {
        const auto time = QFileInfo(record.generations.first()).lastModified().toString("yyyy-MM-dd HH:mm:ss");
        QMessageBox prompt(
            QMessageBox::Question, "发现未正常关闭的图纸",
            QString("%1\n%2\n最近恢复时间   %3\n\n是否作为未保存的新图打开？选择“否”会保留恢复文件。").arg(record.name, record.source, time),
            QMessageBox::Yes | QMessageBox::No, this);
        prompt.setTextFormat(Qt::PlainText);
        if (prompt.exec() != QMessageBox::Yes)
            continue;
        try
        {
            restore(record.key);
        }
        catch (const std::exception &e)
        {
            QMessageBox::warning(this, "恢复失败", QString::fromUtf8(e.what()));
        }
    }
}

void Workspace::managePlugins()
{
    QDialog dialog(this);
    dialog.setWindowTitle("Python 插件");
    dialog.resize(840, 360);
    auto *layout = new QVBoxLayout(&dialog);
    layout->addWidget(new QLabel("只加载可信的本地插件。插件与宿主具有相同的文件访问权限。"));
    auto *table = new QTableWidget(0, 5);
    table->setHorizontalHeaderLabels({"名称", "版本", "状态", "命令", "清单路径"});
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->horizontalHeader()->setStretchLastSection(true);
    layout->addWidget(table);
    auto fill = [&]
    {
        table->setRowCount(0);
        for (const auto &p : scripts.plugins())
        {
            QStringList names;
            for (const auto &name : p.commands)
                names.append(QString::fromStdString(name));
            const QStringList columns{displayName(p.name), displayName(p.version), p.enabled ? "已启用" : "已停用", names.join(", "),
                                      displayName(p.path)};
            const auto row = table->rowCount();
            table->insertRow(row);
            for (int i = 0; i < columns.size(); ++i)
            {
                auto *cell = new QTableWidgetItem(columns[i]);
                cell->setToolTip(columns[i]);
                table->setItem(row, i, cell);
            }
        }
    };
    fill();
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    auto *load = buttons->addButton("加载清单", QDialogButtonBox::ActionRole);
    auto *toggle = buttons->addButton("停用 / 启用", QDialogButtonBox::ActionRole);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    auto run = [&](const std::string &action, const QString &argument)
    {
        try
        {
            auto output = scripts.manage(action, argument);
            if (!output.isEmpty())
                log(output);
            fill();
        }
        catch (const std::exception &e)
        {
            log(QString::fromUtf8(e.what()));
            QMessageBox::warning(&dialog, "插件操作失败", QString::fromUtf8(e.what()));
        }
    };
    connect(load, &QPushButton::clicked, &dialog,
            [&]
            {
                const auto path = QFileDialog::getOpenFileName(&dialog, "加载可信插件", {}, "插件清单 (plugin.json)");
                if (!path.isEmpty())
                    run("load", path);
            });
    connect(toggle, &QPushButton::clicked, &dialog,
            [&]
            {
                const auto row = table->currentRow();
                if (row < 0)
                    return;
                const auto plugin = scripts.plugins().at(row);
                if (plugin.enabled)
                    run("disable", displayName(plugin.id));
                else
                    run("load", displayName(plugin.path));
                table->selectRow(row);
            });
    dialog.exec();
}

void Workspace::open()
{
    const auto file = QFileDialog::getOpenFileName(this, "打开 DWG", {}, "DWG 图纸 (*.dwg)");
    if (!file.isEmpty())
        addDrawing(file);
}

bool Workspace::save(Canvas &canvas, SaveMode mode)
{
    auto &session = canvas.session;
    if (session.busy())
        return false;
    try
    {
        if (mode == SaveMode::Save && session.drawing().hasWorkingFile())
        {
            const auto backup = session.save();
            log(backup.empty() ? "工作图没有未保存的修改" : "已保存   " + canvas.title + "    上一版本   " + displayName(backup.native()));
        }
        else
        {
            const bool copy = mode == SaveMode::Copy;
            auto file = QFileDialog::getSaveFileName(this, copy ? "保存独立副本" : "另存为新的工作图", QFileInfo(canvas.path()).path(),
                                                     "DWG 图纸 (*.dwg)", nullptr, QFileDialog::DontConfirmOverwrite);
            if (file.isEmpty())
                return false;
            if (QFileInfo(file).suffix().isEmpty())
                file += ".dwg";
            if (copy)
            {
                session.saveCopy(file.toStdWString());
                log("副本已校验   " + file + "    当前路径和修改标记保持不变");
                return true;
            }
            session.saveAs(file.toStdWString());
            canvas.title = QFileInfo(canvas.path()).fileName();
            log("已切换到工作图   " + canvas.path());
        }
        discardRecovery(canvas);
        const int index = tabs_->indexOf(&canvas);
        tabs_->setTabText(index, canvas.title);
        tabs_->setTabToolTip(index, canvas.path());
        sync();
        return true;
    }
    catch (const std::exception &e)
    {
        const auto detail = QString::fromUtf8(e.what());
        log("保存失败   " + detail);
        QMessageBox::warning(this, "保存失败，保留当前图纸", detail);
        return false;
    }
}

bool Workspace::confirmClose(Canvas &canvas)
{
    if (canvas.session.busy())
        return false;
    if (!canvas.session.modified())
        return true;
    const auto result = QMessageBox::question(this, "关闭图纸",
                                              canvas.title + (canvas.session.drawing().hasWorkingFile() ? " 有未保存的修改，是否保存并备份上一版本？"
                                                                                                        : " 有未保存的修改，是否另存为新工作图？"),
                                              QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Cancel);
    return result == QMessageBox::Discard || (result == QMessageBox::Save && save(canvas));
}

void Workspace::closeTab(int index)
{
    auto *canvas = static_cast<Canvas *>(tabs_->widget(index));
    if (!canvas || !confirmClose(*canvas))
        return;
    discardRecovery(*canvas);
    tabs_->removeTab(index);
    delete canvas;
}

void Workspace::closeEvent(QCloseEvent *event)
{
    for (int i = 0; i < tabs_->count(); ++i)
        if (!confirmClose(*static_cast<Canvas *>(tabs_->widget(i))))
        {
            event->ignore();
            return;
        }
    // 所有标签确认完再清理。若用户在后一张图取消退出，前面各图的恢复副本仍然保留。
    for (int i = 0; i < tabs_->count(); ++i)
        discardRecovery(*static_cast<Canvas *>(tabs_->widget(i)));
    event->accept();
}
} // namespace pythonoda
