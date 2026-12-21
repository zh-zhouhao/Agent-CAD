#include "recording/recording_window.h"
#include "scripting/python_console.h"
#include "workspace/workspace.h"
#include <QAction>
#include <QCloseEvent>
#include <QDateTime>
#include <QFileDialog>
#include <QFileInfo>
#include <QMenu>
#include <QMessageBox>
#include <QSettings>
#include <QStatusBar>
#include <QTabWidget>

namespace pythonoda
{
namespace
{
#ifdef AGENT_OCCT
constexpr auto recentKey = "recentOcct";
constexpr auto nativeFilter = "Agent-CAD 工程 (*.agcad)";
constexpr auto openFilter = "工程和三维实体 (*.agcad *.step *.stp);;Agent-CAD 工程 (*.agcad);;STEP 实体 (*.step *.stp)";
#else
constexpr auto recentKey = "recent";
constexpr auto nativeFilter = "DWG 图纸 (*.dwg)";
constexpr auto openFilter = nativeFilter;
#endif
bool supportedFile(const QString &file)
{
#ifdef AGENT_OCCT
    if (file.endsWith(".step", Qt::CaseInsensitive) || file.endsWith(".stp", Qt::CaseInsensitive))
        return true;
#endif
    return file.endsWith(CAD_FILE_EXT, Qt::CaseInsensitive);
}
} // namespace

void Workspace::loadPreferences(const QString &file)
{
    preferences_ = file;
    QSettings config(file, QSettings::IniFormat);
    config.setIniCodec("UTF-8");
    const auto recent = config.value(recentKey).toStringList();
    const auto geometry = config.value("geometry").toByteArray();
    const auto layoutState = config.value("dockLayout").toByteArray();
    const auto snap = config.value("snap", true).toString();
    if (config.status() != QSettings::NoError)
    {
        log("工作区设置无法读取，已使用默认布局");
        return;
    }
    for (const auto &path : recent)
        if (recent_.size() < 10 && QDir::isAbsolutePath(path) && supportedFile(path) && !recent_.contains(path, Qt::CaseInsensitive))
            recent_.append(path);
    if (!geometry.isEmpty() && !restoreGeometry(geometry))
        log("窗口位置已失效，已采用默认大小");
    if (!layoutState.isEmpty() && !restoreDockLayout(layoutState))
        log("面板布局已失效，已恢复默认布局");
    grid_->setChecked(config.value("grid", true).toBool());
    snap_->setChecked(snap != "false");
    ortho_->setChecked(config.value("ortho", false).toBool());
}

void Workspace::savePreferences()
{
    if (preferences_.isEmpty())
        return;
    QSettings config(preferences_, QSettings::IniFormat);
    config.setIniCodec("UTF-8");
    config.setValue("geometry", saveGeometry());
    config.setValue("dockLayout", saveDockLayout());
    config.setValue("grid", grid_->isChecked());
    config.setValue("snap", snap_->isChecked());
    config.setValue("ortho", ortho_->isChecked());
    config.setValue(recentKey, recent_);
    config.sync();
    if (config.status() != QSettings::NoError)
        log("工作区设置写入失败，图纸保存不受影响");
}

void Workspace::remember(const QString &path)
{
    if (path.isEmpty())
        return;
    for (int i = recent_.size() - 1; i >= 0; --i)
        if (!recent_[i].compare(path, Qt::CaseInsensitive))
            recent_.removeAt(i);
    recent_.prepend(path);
    if (recent_.size() > 10)
        recent_.removeLast();
}

void Workspace::populateRecent()
{
    recentMenu_->clear();
    if (recent_.isEmpty())
    {
        recentMenu_->addAction("暂无最近打开的图纸")->setEnabled(false);
        return;
    }
    for (const auto &path : recent_)
    {
        auto *action = recentMenu_->addAction(QDir::toNativeSeparators(path).replace("&", "&&"));
        connect(action, &QAction::triggered, this,
                [this, path]
                {
                    try
                    {
                        addDrawing(path);
                    }
                    catch (const std::exception &e)
                    {
                        log("无法打开最近图纸   " + QString::fromUtf8(e.what()));
                    }
                });
    }
    recentMenu_->addSeparator();
    connect(recentMenu_->addAction("清空最近记录"), &QAction::triggered, this,
            [this]
            {
                recent_.clear();
                savePreferences();
            });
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

void Workspace::open()
{
    const auto file = QFileDialog::getOpenFileName(this, "打开图纸", {}, openFilter);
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
            log(backup.empty() ? "工作图没有未保存的修改"
                               : "已保存   " + canvas.title + "    上一版本   " + QString::fromStdWString(backup.native()));
        }
        else
        {
            const bool step = mode == SaveMode::Step;
            const bool copy = mode == SaveMode::Copy || step;
            auto file = QFileDialog::getSaveFileName(this,
                                                     step   ? "导出全部实体（含隐藏层，不含二维图元）"
                                                     : copy ? "保存独立副本"
                                                            : "另存为新的工作图",
                                                     QFileInfo(canvas.path()).path(), step ? "STEP 实体 (*.step *.stp)" : nativeFilter, nullptr,
                                                     QFileDialog::DontConfirmOverwrite);
            if (file.isEmpty())
                return false;
            if (QFileInfo(file).suffix().isEmpty())
                file += step ? ".step" : CAD_FILE_EXT;
            if (step && !file.endsWith(".step", Qt::CaseInsensitive) && !file.endsWith(".stp", Qt::CaseInsensitive))
                throw std::invalid_argument("请选择 .step 或 .stp 文件名");
            if (!step && !file.endsWith(CAD_FILE_EXT, Qt::CaseInsensitive))
                throw std::invalid_argument("请选择 " CAD_FILE_EXT " 文件名");
            if (copy)
            {
                session.saveCopy(file.toStdWString());
                log(QString(step ? "已导出并校验三维实体   " : "副本已校验   ") + file + "    当前路径和修改标记保持不变");
                return true;
            }
            session.saveAs(file.toStdWString());
            canvas.title = QFileInfo(canvas.path()).fileName();
            remember(canvas.path());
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
    if (recorder_ && !recorder_->releaseDrawing(canvas))
        return;
    // 用户确认关闭后再清理。取消关闭或仅隐藏面板时保留变量和未执行的草稿。
    try
    {
        scripts.forgetConsole(*canvas);
    }
    catch (const std::exception &e)
    {
        statusBar()->showMessage("Python 会话清理失败   " + QString::fromUtf8(e.what()), 5000);
    }
    if (pythonConsole_)
        pythonConsole_->forget(canvas);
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
    if (recorder_ && !recorder_->confirmExit())
    {
        event->ignore();
        return;
    }
    // 所有标签确认完再清理。若用户在后一张图取消退出，前面各图的恢复副本仍然保留。
    for (int i = 0; i < tabs_->count(); ++i)
        discardRecovery(*static_cast<Canvas *>(tabs_->widget(i)));
    savePreferences();
    event->accept();
}
} // namespace pythonoda
