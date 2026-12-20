#include "workspace.h"
#include "python_console.h"
#include "recording_window.h"
#include "ui/icons.h"
#include <QAction>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTabWidget>
#include <QTableWidget>
#include <QTimer>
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
    auto *timer = new QTimer(this);
    timer->setInterval(5 * 60 * 1000);
    connect(timer, &QTimer::timeout, this, &Workspace::checkpoint);
    timer->start();
    resize(1360, 820);
    buildPanels();
    buildActions();
    sync();
    log("中键平移  ·  滚轮缩放  ·  Esc 取消  ·  F1 命令帮助");
}

Canvas *Workspace::current() const
{
    return static_cast<Canvas *>(tabs_->currentWidget());
}

void Workspace::log(const QString &text)
{
    history_->appendPlainText(text);
    // 紧凑窗口可能只容纳两条历史。让本次命令结果可见，用户正在复制时保留选区。
    if (!history_->textCursor().hasSelection())
        history_->verticalScrollBar()->setValue(history_->verticalScrollBar()->maximum());
    if (isVisible() && !history_->isVisible())
        statusBar()->showMessage(text.section('\n', 0, 0), 5000);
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
    canvas->toolChanged = [this] { syncActions(); };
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
    assignLayer_->setEnabled(active && !current()->session.selection().empty());
    if (current())
    {
        const auto name = displayName(current()->session.layer());
        currentLayer_->setCurrentIndex(layers_->currentRow());
        currentLayer_->setToolTip("绘制图层   " + name);
    }
    lockLayer_->setEnabled(active);
    hideLayer_->setEnabled(active);
    if (!active)
        return;
    const auto &s = current()->session;
    const auto &state = s.model().layers.at(s.layer());
    lockLayer_->setIcon(ui::icon(state.locked ? ui::Glyph::Unlock : ui::Glyph::Lock));
    hideLayer_->setIcon(ui::icon(state.off ? ui::Glyph::Visible : ui::Glyph::Hidden));
    lockLayer_->setText(state.locked ? "解锁" : "锁定");
    hideLayer_->setText(state.frozen ? "已冻结" : state.off ? "显示" : "隐藏");
    hideLayer_->setEnabled(!state.frozen);
}

void Workspace::sync()
{
    const QSignalBlocker block(layers_);
    syncActions();
    currentLayer_->clear();
    layers_->clear();
    properties_->setRowCount(0);
    selection_->clear();
    summary_->clear();
    syncLayerActions();
    auto *page = current();
    if (pythonConsole_)
        pythonConsole_->bind(page);
    if (recorder_)
        recorder_->sync();
    if (!page)
    {
        setWindowTitle("PythonOda   ·   本机评估版");
        return;
    }
    const auto &session = page->session;
    const auto &model = session.model();
    tabs_->setTabText(tabs_->currentIndex(), page->title + (session.modified() ? " *" : ""));
    setWindowTitle(tabs_->tabText(tabs_->currentIndex()) + "   —   PythonOda   ·   本机评估版");
    for (const auto &[name, state] : model.layers)
    {
        auto *row =
            new QListWidgetItem(displayName(name) + (state.locked ? "   · 锁定" : "") + (state.off || state.frozen ? "   · 隐藏" : ""), layers_);
        row->setData(Qt::UserRole, displayName(name));
        row->setIcon(ui::icon(state.locked ? ui::Glyph::Lock : state.off || state.frozen ? ui::Glyph::Hidden : ui::Glyph::Layer));
        currentLayer_->addItem(row->icon(), displayName(name));
        row->setToolTip(row->text());
        if (name == session.layer())
            layers_->setCurrentItem(row);
    }
    filterLayers();
    summary_->setText(QString("模型空间     %1      |      实体  %2      图层  %3")
                          .arg(model.insertionUnits == 4 ? "毫米" : "图纸单位")
                          .arg(model.entities.size())
                          .arg(model.layers.size()));
    selection_->setText(session.selection().empty() ? "当前图纸" : QString("已选择  %1  个对象").arg(session.selection().size()));
    auto entry = [&](const QString &label, const QString &value, const QString &edit = {})
    {
        const int row = properties_->rowCount();
        properties_->insertRow(row);
        auto *key = new QTableWidgetItem(label);
        key->setForeground(QColor("#a3b7cd"));
        properties_->setItem(row, 0, key);
        auto *cell = new QTableWidgetItem(value);
        cell->setToolTip(value);
        properties_->setItem(row, 1, cell);
        if (!edit.isEmpty())
        {
            cell->setData(Qt::UserRole, edit);
            cell->setForeground(QColor("#5fdec0"));
            cell->setIcon(ui::icon(ui::Glyph::Edit));
            cell->setToolTip(value + "\n双击编辑，按 Esc 取消");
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
    entry("句柄", QString::fromStdString(formatHandle(id)));
    entry("图层", displayName(item.layer));
    if (const auto *t = std::get_if<TextLabel>(&item.geometry))
    {
        entry("文字", displayName(t->content));
        entry("插入点", formatPoint(t->position));
        entry("字高", QString::number(t->height, 'g', 10));
        entry("旋转角", QString::number(t->rotation * 180 / pi, 'g', 10) + "°");
    }
    if (const auto *d = std::get_if<Dimension>(&item.geometry))
    {
        entry("标注", d->kind == DimensionKind::Aligned  ? "对齐"
                      : d->kind == DimensionKind::Linear ? "线性"
                      : d->kind == DimensionKind::Radius ? "半径"
                                                         : "直径");
        if (item.planar())
            entry("几何尺寸", QString::number(d->measurement(), 'g', 10));
        entry("第一点", formatPoint(d->first));
        entry("第二点", formatPoint(d->second));
    }
    if (const auto *b = std::get_if<BlockInstance>(&item.geometry))
    {
        entry("块名", displayName(b->name));
        entry("插入点", formatPoint(b->position));
        entry("比例 X / Y", QString("%1 / %2").arg(b->scale.x).arg(b->scale.y));
        entry("旋转角", QString::number(b->rotation * 180 / pi, 'g', 10) + "°");
    }
    if (const auto *line = std::get_if<Line>(&item.geometry))
    {
        entry("起点", formatPoint(line->start), editPoint("STARTPOINT", line->start));
        entry("终点", formatPoint(line->end), editPoint("ENDPOINT", line->end));
        entry("长度", QString::number(std::hypot(line->end.x - line->start.x, line->end.y - line->start.y, line->end.z - line->start.z), 'g', 10));
    }
    if (const auto *arc = std::get_if<Arc>(&item.geometry))
    {
        entry("圆心", formatPoint(arc->center));
        entry("半径", QString::number(arc->radius, 'g', 10));
        entry("圆心角", QString::number(arc->sweep * 180 / pi, 'g', 10) + "°");
        entry("弧长", QString::number(arc->radius * arc->sweep, 'g', 10));
        if (item.planar())
        {
            entry("起点", formatPoint(arcPoint(*arc, 0)));
            entry("终点", formatPoint(arcPoint(*arc, 1)));
        }
    }
    if (const auto *path = std::get_if<Polyline>(&item.geometry))
    {
        entry("顶点数", QString::number(path->points.size()));
        entry("闭合", path->closed ? "是" : "否");
        if (item.planar() && !path->points.empty())
        {
            double length = 0;
            for (std::size_t i = 1; i < path->points.size() + std::size_t(path->closed); ++i)
            {
                const auto a = path->points[i - 1], b = path->points[i % path->points.size()];
                length += std::hypot(b.x - a.x, b.y - a.y);
            }
            entry("总长", QString::number(length, 'g', 10));
        }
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
            if (!runPlugin(line.trimmed().toUpper()))
                return;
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

} // namespace pythonoda
