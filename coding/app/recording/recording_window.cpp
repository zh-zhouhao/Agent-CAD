#include "recording/recording_window.h"
#include "ui/icons.h"
#include "ui/python_editor.h"
#include "workspace/workspace.h"
#include <QApplication>
#include <QComboBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSplitter>
#include <QStatusBar>
#include <QTextCursor>
#include <QVBoxLayout>

namespace pythonoda
{
namespace
{
using ui::Glyph;

QLabel *label(const QString &text, bool muted = false)
{
    auto *item = new QLabel(text);
    item->setTextFormat(Qt::PlainText);
    if (muted)
        item->setObjectName("muted");
    return item;
}

QPushButton *button(const char *name, const QString &caption, Glyph glyph)
{
    auto *item = new QPushButton(ui::icon(glyph), caption);
    item->setObjectName(QString("rec.") + name);
    return item;
}

// 显示目标图的几何位置，让用户可以区分同一图层、同一类型的两个对象。
QString identifyTarget(Handle id, const EntityInfo &entity)
{
    QString text = QString::fromStdString(formatHandle(id)) + " · " + QString::fromStdWString(entity.layer);
    auto point = [&](Point3d p) { text += QString("   (%1, %2)").arg(p.x, 0, 'g', 9).arg(p.y, 0, 'g', 9); };
    if (const auto *circle = std::get_if<Circle>(&entity.geometry))
    {
        point(circle->center);
        text += QString("  R%1").arg(circle->radius);
    }
    else if (const auto *line = std::get_if<Line>(&entity.geometry))
    {
        point(line->start);
        point(line->end);
    }
    else if (const auto *arc = std::get_if<Arc>(&entity.geometry))
        point(arc->center);
    else if (const auto *path = std::get_if<Polyline>(&entity.geometry); path && !path->points.empty())
        point(path->points.front());
    return text;
}

void clearRows(QFormLayout *form)
{
    while (form->rowCount())
        form->removeRow(0);
}
} // namespace

RecordingWindow::RecordingWindow(Workspace &host) : QWidget(&host, Qt::Window), host_(host)
{
    setObjectName("drawingRecorder");
    setWindowTitle("绘图录制器   —   " + QApplication::applicationName());
    setWindowIcon(ui::icon(Glyph::Record));
    setAttribute(Qt::WA_DontShowOnScreen, host.testAttribute(Qt::WA_DontShowOnScreen));
    resize(1080, 720);
    setMinimumSize(790, 480);
    setStyleSheet(R"qss(
        QWidget#drawingRecorder { background:#202b38; }
        QWidget#controls { background:#263443; }
        QScrollArea { border:0; background:#263443; }
        QLabel[heading="true"] { color:#e7f2ff; font-weight:600; }
        QPushButton { padding:6px 10px; }
        QPushButton#recStart:enabled, QPushButton#recPlay:enabled { background:#186398; border:1px solid #418fc2; color:white; }
        QPushButton#recStart:hover, QPushButton#recPlay:hover { background:#2278af; }
        QPushButton#recStop { background:#853745; border-color:#b45661; color:white; }
    )qss");
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 14, 16, 12);
    layout->setSpacing(12);
    auto *top = new QHBoxLayout;
    layout->addLayout(top);
    start_ = button("start", "开始录制", Glyph::Record);
    start_->setObjectName("recStart");
    stop_ = button("stop", "停止并生成", Glyph::Record);
    stop_->setObjectName("recStop");
    cancel_ = button("cancel", "放弃录制", Glyph::Close);
    top->addWidget(start_);
    top->addWidget(stop_);
    top->addWidget(cancel_);
    state_ = label({});
    state_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    top->addSpacing(8);
    top->addWidget(state_, 1);
    save_ = button("save", "导出 .py", Glyph::Save);
    top->addWidget(save_);

    // 开始后收起窗口让出画布。状态栏按钮始终标明录制来源，可直接停止并查看结果。
    indicator_ = button("indicator", {}, Glyph::Record);
    indicator_->setStyleSheet("QPushButton{color:#ffb6bb; background:#522c38; border-color:#a55563; padding:2px 8px;}");
    host.statusBar()->insertPermanentWidget(0, indicator_);
    connect(indicator_, &QPushButton::clicked, this,
            [this]
            {
                present();
                finish();
            });
    auto *split = new QSplitter;
    layout->addWidget(split, 1);
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setMinimumWidth(246);
    auto *controls = new QWidget;
    controls->setObjectName("controls");
    scroll->setWidget(controls);
    split->addWidget(scroll);
    auto *left = new QVBoxLayout(controls);
    left->setContentsMargins(14, 12, 14, 12);
    left->setSpacing(10);
    auto heading = [](const QString &text)
    {
        auto *title = label(text);
        title->setProperty("heading", true);
        return title;
    };
    auto *row = new QHBoxLayout;
    row->addWidget(heading("模板参数"));
    row->addStretch();
    reset_ = button("reset", "还原", Glyph::Undo);
    row->addWidget(reset_);
    left->addLayout(row);
    parameters_ = new QFormLayout;
    parameters_->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    left->addLayout(parameters_);
    hint_ = label({}, true);
    hint_->setWordWrap(true);
    left->addWidget(hint_);
    left->addSpacing(8);
    left->addWidget(heading("回放对象"));
    binding_ = label({}, true);
    binding_->setWordWrap(true);
    left->addWidget(binding_);
    targets_ = new QFormLayout;
    targets_->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    left->addLayout(targets_);
    left->addStretch();
    left->addWidget(heading("发布为 CAD 命令"));
    command_ = new QLineEdit;
    command_->setObjectName("rec.command");
    command_->setPlaceholderText("命令名，例如 PLATE4");
    command_->setMaxLength(64);
    left->addWidget(command_);
    auto *commands = new QHBoxLayout;
    publish_ = button("publish", "发布插件", Glyph::Plugin);
    load_ = button("load", "加载插件", Glyph::Open);
    commands->addWidget(publish_);
    commands->addWidget(load_);
    left->addLayout(commands);
    auto *code = new QWidget;
    auto *right = new QVBoxLayout(code);
    right->setContentsMargins(10, 0, 0, 0);
    auto *caption = new QHBoxLayout;
    caption->addWidget(heading("Python 脚本预览"));
    caption->addStretch();
    auto *jump = button("operations", "定位绘图代码", Glyph::Search);
    caption->addWidget(jump);
    caption->addSpacing(8);
    validation_ = label({}, true);
    caption->addWidget(validation_);
    right->addLayout(caption);
    preview_ = new ui::PythonEditor;
    preview_->setObjectName("rec.preview");
    preview_->setReadOnly(true);
    preview_->setPlaceholderText("开始录制后，在当前图纸绘图。\n\n点击主窗口底部的「停止录制」生成脚本。\n\n可录制建层、直线、圆、矩形、多段线、圆弧"
                                 "、移动、改层、复制和旋转。\n未提交的预览、视图缩放和选择动作不会写入脚本。");
    right->addWidget(preview_);
    jump->setEnabled(false);
    connect(preview_, &QPlainTextEdit::textChanged, jump, [this, jump] { jump->setEnabled(!preview_->document()->isEmpty()); });
    connect(jump, &QPushButton::clicked, this,
            [this]
            {
                const auto cursor = preview_->document()->find("with doc.transaction(");
                if (!cursor.isNull())
                {
                    preview_->setTextCursor(cursor);
                    preview_->centerCursor();
                    preview_->setFocus();
                }
            });
    split->addWidget(code);
    split->setChildrenCollapsible(false);
    split->setStretchFactor(1, 1);
    split->setSizes({292, 736});

    auto *bottom = new QHBoxLayout;
    destination_ = label({});
    destination_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    bottom->addWidget(destination_, 1);
    fresh_ = button("fresh", "新图回放", Glyph::New);
    play_ = button("play", "回放到当前图", Glyph::Run);
    play_->setObjectName("recPlay");
    auto *back = button("back", "返回图纸", Glyph::Document);
    back->setToolTip("收起窗口，保留当前模板。Ctrl+Shift+M 重新打开。");
    connect(back, &QPushButton::clicked, this,
            [this]
            {
                hide();
                host_.activateWindow();
                if (host_.current())
                    host_.current()->setFocus();
                host_.statusBar()->showMessage("按 Ctrl+Shift+M 继续使用绘图录制器", 5000);
            });
    bottom->addWidget(back);
    bottom->addWidget(fresh_);
    bottom->addWidget(play_);
    layout->addLayout(bottom);
    notice_ = label({});
    notice_->setObjectName("rec.notice");
    notice_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    notice_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    layout->addWidget(notice_);
    connect(start_, &QPushButton::clicked, this, [this] { attempt([this] { start(); }); });
    connect(stop_, &QPushButton::clicked, this, [this] { finish(); });
    connect(cancel_, &QPushButton::clicked, this,
            [this]
            {
                if (source_ && QMessageBox::question(this, "放弃录制", "仅清除本次录制，图纸上的编辑将保留。继续吗？",
                                                     QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes)
                    attempt(
                        [this]
                        {
                            source_->session.stopRecording();
                            source_.clear();
                            sync();
                            report("本次录制已放弃，图纸未改变。");
                        });
            });
    connect(reset_, &QPushButton::clicked, this,
            [this]
            {
                attempt(
                    [this]
                    {
                        product_->configure({});
                        resetParameters();
                    });
            });
    connect(play_, &QPushButton::clicked, this, [this] { play(false); });
    connect(fresh_, &QPushButton::clicked, this, [this] { play(true); });
    connect(save_, &QPushButton::clicked, this, [this] { attempt([this] { saveScript(); }); });
    connect(command_, &QLineEdit::textChanged, this,
            [this]
            {
                manifest_.clear();
                updateButtons();
            });
    connect(publish_, &QPushButton::clicked, this, [this] { attempt([this] { publish(); }); });
    connect(load_, &QPushButton::clicked, this,
            [this]
            {
                attempt(
                    [this]
                    {
                        host_.scripts.manage("load", manifest_);
                        report("插件已加载。在 CAD 命令行输入 " + command_->text().trimmed().toUpper() + " 执行。");
                        manifest_.clear();
                    });
            });
    report("录制仅跟随开始时的图纸。回放会写入目标图，可一次撤销。");
    sync();
}

void RecordingWindow::present()
{
    sync();
    showNormal();
    raise();
    activateWindow();
}

void RecordingWindow::report(const QString &message, bool error)
{
    notice_->setToolTip(message);
    notice_->setStyleSheet(error ? "color:#ff999f;" : "color:#a6c4de;");
    notice_->setText(message.section('\n', 0, 0));
}

bool RecordingWindow::attempt(const std::function<void()> &task)
{
    try
    {
        task();
        updateButtons();
        return true;
    }
    catch (const std::exception &error)
    {
        report(QString::fromUtf8(error.what()), true);
        updateButtons();
        return false;
    }
}

void RecordingWindow::start()
{
    auto *page = host_.current();
    if (!page || source_)
        return;
    if (product_ && (!valid_ || exported_ != product_->source()) &&
        QMessageBox::question(this, "重新录制", "当前脚本还未导出。开始新录制后将替换此脚本，继续吗？", QMessageBox::Yes | QMessageBox::No,
                              QMessageBox::No) != QMessageBox::Yes)
        return;
    page->cancelPreview();
    page->session.startRecording();
    source_ = page;
    product_.reset();
    valid_ = false;
    exported_.clear();
    manifest_.clear();
    command_->clear();
    fields_.clear();
    clearRows(parameters_);
    preview_->clear();
    updateTargets();
    sync();
    report("回到源图继续绘制，完成后点击「停止并生成」。不支持的步骤可在源图中撤销。");
    hide();
    host_.activateWindow();
    page->setFocus();
}

bool RecordingWindow::finish()
{
    if (!source_)
        return true;
    return attempt(
        [this]
        {
            auto &session = source_->session;
            const auto count = session.recordedCount();
            // 生成失败要保留整份录制和重做分支，便于回到源图撤销不支持的步骤。
            if (count)
                product_ = std::make_unique<DrawingTemplate>(host_.scripts, session.recordedCommands());
            session.stopRecording();
            summary_ = count ? QString("%1   ·   已录制 %2 步").arg(source_->title).arg(count) : QString();
            source_.clear();
            sync();
            if (!product_)
            {
                report("未录到已提交的绘图操作。");
                return;
            }
            updateTargets();
            resetParameters();
        });
}

bool RecordingWindow::releaseDrawing(Canvas *page)
{
    if (page != source_)
        return true;
    present();
    return finish();
}

bool RecordingWindow::confirmExit()
{
    if (source_ && !finish())
    {
        present();
        return false;
    }
    if (!product_ || (valid_ && exported_ == product_->source()))
        return true;
    present();
    return QMessageBox::question(this, "退出绘图录制器", "当前模板尚未导出。直接退出会丢失模板，仍要退出吗？", QMessageBox::Yes | QMessageBox::No,
                                 QMessageBox::No) == QMessageBox::Yes;
}

void RecordingWindow::resetParameters()
{
    fields_.clear();
    clearRows(parameters_);
    for (const auto &item : product_->parameters())
    {
        const auto row = item.toObject();
        const auto key = row.value("key").toString();
        auto *edit = new QLineEdit(QString::number(row.value("original").toDouble(), 'g', QLocale::FloatingPointShortest));
        edit->setObjectName("rec." + key);
        edit->setAccessibleName(row.value("label").toString());
        edit->setToolTip(key + "   ·   录制值 " + edit->text());
        parameters_->addRow(edit->accessibleName(), edit);
        fields_.insert(key, edit);
        connect(edit, &QLineEdit::textChanged, this, [this] { updatePreview(); });
    }
    updatePreview();
}

void RecordingWindow::updatePreview()
{
    manifest_.clear();
    valid_ = false;
    if (!attempt(
            [this]
            {
                QJsonObject values;
                for (auto it = fields_.cbegin(); it != fields_.cend(); ++it)
                    values.insert(it.key(), input::number(it.value()->text()));
                product_->configure(values);
                const auto scroll = preview_->verticalScrollBar()->value();
                preview_->setPlainText(product_->source());
                preview_->verticalScrollBar()->setValue(scroll);
                valid_ = true;
                report(product_->ambiguous() ? "请逐项指定目标。导出后须显式传入 targets，不能直接发布为无参数命令。"
                                             : "回放将写入目标图，可一次撤销。成功回放当前参数后可以发布插件。");
            }))
        preview_->clear();
}

void RecordingWindow::updateTargets()
{
    choices_.clear();
    clearRows(targets_);
    if (!product_ || product_->targets().isEmpty())
    {
        binding_->setText(product_ ? "所有对象都由脚本创建，无需预选。" : "使用录制前已有的对象时，回放前需在目标图重新选择。");
        return;
    }
    const auto expected = product_->targets();
    QStringList kinds;
    for (const auto &kind : expected)
        kinds.append(kind.toString());
    if (!product_->ambiguous())
    {
        binding_->setText(QString("请在目标图选择 %1 个对象，按类型自动匹配。\n%2").arg(kinds.size()).arg(kinds.join("、")));
        return;
    }
    binding_->setText("同类对象用途不同。请从目标图的选集中逐项指定，编号对应脚本中的 target 变量。");
    for (int i = 0; i < kinds.size(); ++i)
    {
        auto *box = new QComboBox;
        box->setObjectName("rec.target_" + QString::number(i + 1));
        box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        box->addItem("请选择 " + kinds.at(i), -1);
        box->setToolTip("当前图纸的句柄、图层和几何坐标");
        int index = 0;
        for (const auto handle : selection_)
        {
            const auto &entity = bound_->session.model().entities.at(handle);
            if (QString::fromStdWString(entity.scriptType()) == kinds.at(i))
                box->addItem(identifyTarget(handle, entity), index);
            ++index;
        }
        choices_.append(box);
        targets_->addRow(QString("目标 %1").arg(i + 1), box);
        connect(box, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this] { updateButtons(); });
    }
}

void RecordingWindow::sync()
{
    auto *page = host_.current();
    const auto *source = source_.data();
    const auto title = source ? source->title : QString();
    if (source)
    {
        const bool active = page == source;
        const auto count = source->session.recordedCount();
        state_->setText(QString("%1   ·   %2   ·   %3 步").arg(title, active ? "正在录制" : "已切图，录制暂停").arg(count));
        indicator_->setText(QString("%1  %2 步   ■ 停止录制").arg(active ? "录制中" : "已暂停").arg(count));
        indicator_->setToolTip("录制源图   " + title + "   ·   点击停止并生成脚本");
    }
    else
        state_->setText(product_ ? summary_ : "在当前图纸上录制绘图操作");
    state_->setToolTip(state_->text());
    indicator_->setVisible(source != nullptr);
    destination_->setText(page ? QString("当前图纸    %1     ·     已选 %2 个对象").arg(page->title).arg(page->session.selection().size())
                               : "尚未打开图纸");
    destination_->setToolTip(destination_->text());
    // 文档、版本或选集变动后使手动映射失效，禁止沿用旧选择中的位置。
    if (bound_ != page || (page && (selection_ != page->session.selection() || revision_ != page->session.revision())) ||
        (!page && !selection_.empty()))
    {
        bound_ = page;
        selection_ = page ? page->session.selection() : std::set<Handle>{};
        revision_ = page ? page->session.revision() : 0;
        updateTargets();
    }
    updateButtons();
}

void RecordingWindow::updateButtons()
{
    const bool ready = product_ && valid_ && !source_;
    const bool verified = ready && product_->validated();
    start_->setVisible(!source_);
    start_->setEnabled(host_.current() != nullptr);
    stop_->setVisible(source_);
    cancel_->setVisible(source_);
    save_->setEnabled(ready);
    reset_->setEnabled(!fields_.isEmpty());
    hint_->setText(!product_           ? "停止后可调整插入点、长度和高度。"
                   : fields_.isEmpty() ? "这段录制没有可调尺寸。"
                                       : "按图纸单位输入。长度 W 沿 X 轴，高度 H 沿 Y 轴。圆半径保持录制值。");
    fresh_->setEnabled(ready && product_->targets().isEmpty());
    std::set<int> assigned;
    for (auto *choice : choices_)
        assigned.insert(choice->currentData().toInt());
    bool matched = assigned.size() == std::size_t(choices_.size()) && !assigned.count(-1);
    if (ready && !product_->targets().isEmpty() && !product_->ambiguous())
    {
        QStringList selected, expected;
        for (const auto id : selection_)
            selected.append(QString::fromStdWString(bound_->session.model().entities.at(id).scriptType()));
        for (const auto &kind : product_->targets())
            expected.append(kind.toString());
        selected.sort();
        expected.sort();
        matched = selected == expected;
    }
    play_->setEnabled(ready && host_.current() && matched);
    play_->setToolTip(matched ? "执行预览中的脚本，写入当前图纸" : "请按回放对象要求选择，不能重复指定同一对象");
    command_->setEnabled(ready && !product_->ambiguous());
    publish_->setEnabled(verified && !product_->ambiguous() && !command_->text().trimmed().isEmpty());
    publish_->setToolTip("先成功回放当前参数，再输入命令名。根据命令名创建新的插件目录。");
    load_->setEnabled(!manifest_.isEmpty());
    validation_->setText(verified ? "已通过回放验证" : ready ? "待回放验证" : product_ ? "请修正参数" : "只读");
    validation_->setStyleSheet(verified ? "color:#64dfbc;" : "color:#99adc3;");
}

void RecordingWindow::play(bool fresh)
{
    attempt(
        [this, fresh]
        {
            if (fresh)
                host_.addDrawing();
            auto *page = host_.current();
            if (!page || !valid_)
                return;
            if (!choices_.isEmpty() && (bound_ != page || selection_ != page->session.selection() || revision_ != page->session.revision()))
            {
                sync();
                throw std::invalid_argument("图纸或选集已变化，请重新指定目标");
            }
            QJsonArray order;
            for (auto *box : choices_)
                order.append(box->currentData().toInt());
            product_->play(*page, order);
            page->refresh(true);
            report("已在 " + page->title + " 回放。返回图纸后按 Ctrl+Z 可撤销整段操作。");
        });
}

void RecordingWindow::saveScript()
{
    QFileDialog dialog(this, "导出绘图脚本", "drawing.py", "Python 脚本 (*.py)");
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setDefaultSuffix("py");
    if (!dialog.exec())
        return;
    const auto path = dialog.selectedFiles().first();
    product_->saveScript(path);
    exported_ = product_->source();
    report("已导出   " + QDir::toNativeSeparators(path));
}

void RecordingWindow::publish()
{
    const auto folder = QFileDialog::getExistingDirectory(this, "选择插件的上级目录");
    if (folder.isEmpty())
        return;
    manifest_ = product_->publish(folder, command_->text());
    exported_ = product_->source();
    load_->setToolTip("加载刚发布的插件   " + manifest_);
    report("已发布，点击「加载插件」启用   " + QDir::toNativeSeparators(manifest_));
}
} // namespace pythonoda
