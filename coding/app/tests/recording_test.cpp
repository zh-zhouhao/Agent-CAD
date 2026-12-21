#include "recording/drawing_template.h"
#include "workspace/workspace.h"
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <gtest/gtest.h>

namespace agentcad
{
// 不同数据库或撤销后的新分支会分配不同句柄。仅在跨图测试中按新建顺序比较几何与图层。
/// 把模型内实体按创建顺序整理成可比较的快照。
/// @param model 待调整的模型快照副本。
static ModelSnapshot byCreationOrder(ModelSnapshot model)
{
    auto entities = std::move(model.entities);
    model.entities.clear();
    for (auto &item : entities)
        model.entities.emplace(model.entities.size() + 1, std::move(item.second));
    return model;
}

// 每个用例独立创建工作区、解释器和工程文档。
class DrawingRecorder : public ::testing::Test
{
protected:
    Workspace window;

    /// 从工作区查找录制界面里的目标按钮。
    /// @param id 按钮对象名。
    QPushButton *button(const char *id)
    {
        return window.findChild<QPushButton *>(id);
    }

    /// 经工作区动作打开录制器，触发录制并返回窗口。
    QWidget *start()
    {
        auto *action = window.findChild<QAction *>("action.recorder");
        EXPECT_EQ(action->shortcut(), QKeySequence("Ctrl+Shift+M"));
        action->trigger();
        auto *rec = window.findChild<QWidget *>("drawingRecorder");
        EXPECT_TRUE(rec && rec->isWindow() && rec->isVisible());
        button("recStart")->click();
        EXPECT_FALSE(rec->isVisible());
        EXPECT_TRUE(button("rec.indicator")->isVisible());
        return rec;
    }

    /// 启动用于录制用例的独立工作区和图纸。
    void SetUp() override
    {
        window.setAttribute(Qt::WA_DontShowOnScreen);
        window.addDrawing();
        window.show();
        QApplication::processEvents();
    }
};

/// 验证三维录制通过局部引用回放，保留实体高程。
TEST_F(DrawingRecorder, ReplaysSolidOperationsWithLocalReferencesAndElevation)
{
    auto &s = window.current()->session;
    s.startRecording();
    s.execute("BOX 1,2,3 40 30 8");
    auto target = *s.selection().begin();
    s.execute("CYLINDER 8,9,-1 3 15");
    s.apply({CombineSolids{target, *s.selection().begin(), BooleanKind::Subtract}});
    s.select({target}, false, false);
    s.execute("MOVE 0,0,20");
    s.execute("SCALE3D 1.25");
    DrawingTemplate drawing(window.scripts, s.stopRecording());
    ASSERT_EQ(drawing.parameters().size(), 4);
    window.addDrawing();
    auto *out = window.current();
    drawing.play(*out);
    EXPECT_EQ(firstDifference(byCreationOrder(s.model()), byCreationOrder(out->session.model())), "");
    out->execute("UNDO");
    EXPECT_TRUE(out->session.model().entities.empty());
}

/// 验证文字与标注回放不影响板件模板的尺寸参数。
TEST_F(DrawingRecorder, ReplaysDimensionsAndTextWithoutChangingPlateParameters)
{
    auto *page = window.current();
    auto &s = page->session;
    s.startRecording();
    page->execute("RECTANG 10,20 110,80");
    page->execute("TEXT 20,40 4 0 安装板 'A'");
    s.select({s.model().entities.rbegin()->first}, false, false);
    page->execute("TEXTEDIT 3 0 安装板  B");
    page->execute("CIRCLE 20,30 6");
    page->execute("DIMDIAMETER 20,30 26,30 4");
    page->execute("DIMLINEAR 10,20 110,20 50,8");
    DrawingTemplate drawing(window.scripts, s.stopRecording());
    ASSERT_EQ(drawing.parameters().size(), 4);
    EXPECT_EQ(drawing.parameters().at(2).toObject()["value"].toDouble(), 100);
    EXPECT_EQ(drawing.parameters().at(3).toObject()["value"].toDouble(), 60);
    window.addDrawing();
    auto *out = window.current();
    drawing.play(*out);
    EXPECT_EQ(firstDifference(byCreationOrder(s.model()), byCreationOrder(out->session.model())), "");
    out->execute("UNDO");
    drawing.configure({{"length", 200}, {"height", 120}});
    drawing.play(*out);
    auto &m = out->session.model();
    EXPECT_NEAR(std::get<Dimension>(m.entities.rbegin()->second.geometry).measurement(), 200, 1e-7);
    EXPECT_NEAR(std::get<Dimension>(std::next(m.entities.rbegin())->second.geometry).measurement(), 12, 1e-7);
}

/// 验证块、镜像和阵列录制一次提交并可整体撤销。
TEST_F(DrawingRecorder, ReplaysBlockMirrorAndArraysAsOneCommand)
{
    auto *page = window.current();
    auto &s = page->session;
    s.startRecording();
    page->execute("LINE 4,1 10,1");
    s.select({s.model().entities.begin()->first}, false, false);
    page->execute("BLOCK 定位 4,1");
    page->execute("INSERT 定位 15,20 2 45");
    page->execute("MIRROR 0,0 0,1");
    page->execute("ARRAYPOLAR 0,0 4");
    page->execute("ARRAY 2 2 40 30");
    DrawingTemplate drawing(window.scripts, s.stopRecording());
    window.addDrawing();
    auto *out = window.current();
    drawing.play(*out);
    EXPECT_EQ(firstDifference(byCreationOrder(s.model()), byCreationOrder(out->session.model())), "");
    out->execute("UNDO");
    EXPECT_TRUE(out->session.model().blocks.empty());
    EXPECT_TRUE(out->session.model().entities.empty());
}

/// 验证整段板件回放及带参数插件发布。
TEST_F(DrawingRecorder, ReplaysPlateAsOneCommandAndPublishesParameterizedPlugin)
{
    auto *page = window.current();
    auto &s = page->session;
    s.startRecording();
    page->execute("LAYER 外框");
    page->execute("RECTANG 10,20 110,80");
    page->execute("LAYER 安装孔");
    for (const auto *center : {"20,30", "100,30", "20,70", "100,70"})
        page->execute(QString("CIRCLE %1 6").arg(center));
    DrawingTemplate plate(window.scripts, s.stopRecording());
    EXPECT_TRUE(plate.source().contains("cad.draw.polyline"));
    EXPECT_TRUE(plate.source().contains("circle_4 = cad.draw.circle"));
    EXPECT_FALSE(plate.source().contains("diameter"));
    QStringList keys;
    for (const auto &row : plate.parameters())
        keys.append(row.toObject().value("key").toString());
    EXPECT_EQ(keys, QStringList({"insert_x", "insert_y", "length", "height"}));
    EXPECT_EQ(plate.parameters().at(2).toObject().value("label").toString(), "长度（W）");
    EXPECT_EQ(plate.parameters().at(3).toObject().value("label").toString(), "高度（H）");
    EXPECT_FALSE(plate.source().contains("doc.entity("));
    EXPECT_TRUE(plate.targets().isEmpty());
    EXPECT_FALSE(plate.validated());
    QTemporaryDir dir(QDir::currentPath() + "/recording-XXXXXX");
    ASSERT_TRUE(dir.isValid());
    EXPECT_THROW(plate.publish(dir.path(), "PLATE4"), std::logic_error);
    const auto file = dir.filePath("回放 零件.py");
    plate.saveScript(file);
    window.addDrawing();
    auto *other = window.current();
    auto &next = other->session;
    const auto initial = next.model();
    window.scripts.execute(*other, "script", file);
    EXPECT_EQ(firstDifference(byCreationOrder(s.model()), byCreationOrder(next.model())), "");
    other->execute("UNDO");
    EXPECT_EQ(firstDifference(initial, next.model()), "");
    plate.play(*other);
    EXPECT_EQ(firstDifference(byCreationOrder(s.model()), byCreationOrder(next.model())), "");
    other->execute("UNDO");
    EXPECT_THROW(plate.configure({{"diameter", 10}}), std::runtime_error);
    EXPECT_THROW(plate.configure({{"height", 0}}), std::runtime_error);
    plate.configure({{"insert_x", 200}, {"insert_y", 100}, {"length", 200}, {"height", 120}});
    EXPECT_FALSE(plate.validated());
    plate.play(*other);
    ASSERT_EQ(next.model().entities.size(), 5u);
    const auto &path = std::get<Polyline>(next.model().entities.begin()->second.geometry);
    ASSERT_EQ(path.points.size(), 4u);
    EXPECT_EQ(path.points[0].x, 200);
    EXPECT_EQ(path.points[2].x, 400);
    EXPECT_EQ(path.points[2].y, 220);
    const auto &circle = std::get<Circle>(next.model().entities.rbegin()->second.geometry);
    EXPECT_EQ(circle.center.x, 380);
    EXPECT_EQ(circle.center.y, 200);
    EXPECT_EQ(circle.radius, 6);
    const auto drawing = dir.filePath("参数化四孔板.agcad").toStdWString();
    next.saveCopy(drawing);
    EXPECT_EQ(firstDifference(next.model(), occt::Document::open(drawing)->snapshot()), "");
    plate.saveScript(dir.filePath("参数化四孔板.py"));
    EXPECT_THROW(plate.publish(dir.path(), "LINE"), std::runtime_error);
    EXPECT_THROW(plate.publish(dir.path(), "../BAD"), std::invalid_argument);
    auto manifest = plate.publish(dir.path(), "plate4");
    EXPECT_THROW(plate.publish(dir.path(), "PLATE4"), std::invalid_argument);
    window.scripts.manage("load", manifest);
    EXPECT_TRUE(window.scripts.registered("PLATE4"));
    window.addDrawing();
    window.scripts.execute(*window.current(), "command", "PLATE4");
    EXPECT_EQ(firstDifference(byCreationOrder(next.model()), byCreationOrder(window.current()->session.model())), "");
    window.current()->execute("UNDO");
    EXPECT_EQ(firstDifference(initial, window.current()->session.model()), "");
    // 加载后从真实 CAD 命令行调用。取消、非法尺寸都不能写图或消耗重做记录。
    auto *input = window.findChild<QLineEdit *>("command");
    auto &plugin = window.current()->session;
    const auto revision = plugin.revision();
    bool accept = false;
    int dialogs = 0;
    QTimer answer;
    QObject::connect(&answer, &QTimer::timeout, &window,
                     // 在定时器回调中按测试条件接受或拒绝参数表单，并验证成功案例的字段。
                     [&]
                     {
                         auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                         if (!dialog || dialog->objectName() != "commandParameters")
                             return;
                         ++dialogs;
                         if (!accept || dialogs > 2)
                         {
                             dialog->reject();
                             return;
                         }
                         auto *ok = dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok);
                         EXPECT_EQ(dialog->findChildren<QLineEdit *>().size(), 4);
                         EXPECT_FALSE(dialog->findChild<QLineEdit *>("parameter.diameter"));
                         auto *height = dialog->findChild<QLineEdit *>("parameter.height");
                         EXPECT_EQ(height->text(), "120");
                         height->setText("-1");
                         ok->click();
                         EXPECT_TRUE(dialog->isVisible());
                         EXPECT_EQ(plugin.revision(), revision);
                         height->setText("150");
                         dialog->findChild<QLineEdit *>("parameter.insert_x")->setText("-32");
                         dialog->findChild<QLineEdit *>("parameter.length")->setText("250");
                         EXPECT_TRUE(dialog->grab().save("drawing-command.png"));
                         ok->click();
                     });
    answer.start(15);
    input->setText("plate4");
    QTest::keyClick(input, Qt::Key_Return);
    EXPECT_EQ(dialogs, 1);
    EXPECT_EQ(plugin.revision(), revision);
    EXPECT_TRUE(plugin.canRedo());
    accept = true;
    input->setText("PLATE4");
    QTest::keyClick(input, Qt::Key_Return);
    answer.stop();
    EXPECT_EQ(dialogs, 2);
    ASSERT_EQ(plugin.model().entities.size(), 5u);
    EXPECT_EQ(std::get<Circle>(plugin.model().entities.rbegin()->second.geometry).radius, 6);
    EXPECT_EQ(std::get<Polyline>(plugin.model().entities.begin()->second.geometry).points[2].y, 250);
    EXPECT_EQ(std::get<Polyline>(plugin.model().entities.begin()->second.geometry).points[2].x, 218);
    window.current()->execute("UNDO");
    EXPECT_EQ(firstDifference(initial, plugin.model()), "");
    EXPECT_THROW(window.scripts.execute(*window.current(), "parameterized_command",
                                        R"({"name":"PLATE4","values":{"insert_x":0,"insert_y":0,"length":120,"height":80,"diameter":10}})"),
                 std::runtime_error);
    EXPECT_EQ(firstDifference(initial, plugin.model()), "");
    window.scripts.console(*window.current(), "assert cad.context.parameters == {}", true);
    dir.setAutoRemove(false);
}

/// 验证改变模板尺寸后仍区分原始圆半径，并保留录制的改半径操作。
TEST_F(DrawingRecorder, KeepsDistinctRadiiAndRecordedRadiusEditsWhenResizing)
{
    auto &s = window.current()->session;
    s.startRecording();
    s.execute("CIRCLE 0,0 2.5");
    s.execute("CIRCLE 20,30 4");
    s.select({s.model().entities.rbegin()->first}, false, false);
    s.execute("RADIUS 7.25");
    DrawingTemplate job(window.scripts, s.stopRecording());
    EXPECT_EQ(job.parameters().size(), 4);
    EXPECT_FALSE(job.source().contains("diameter"));
    job.configure({{"insert_x", -5}, {"insert_y", 10}, {"length", 100}, {"height", 60}});
    window.addDrawing();
    job.play(*window.current());
    const auto &items = window.current()->session.model().entities;
    ASSERT_EQ(items.size(), 2u);
    const auto &first = std::get<Circle>(items.begin()->second.geometry);
    const auto &second = std::get<Circle>(items.rbegin()->second.geometry);
    EXPECT_EQ(first.center.x, -5);
    EXPECT_EQ(first.center.y, 10);
    EXPECT_EQ(first.radius, 2.5);
    EXPECT_EQ(second.center.x, 95);
    EXPECT_EQ(second.center.y, 70);
    EXPECT_EQ(second.radius, 7.25);
}

/// 验证回放绑定当前目标图的对象，后续步骤失败时回滚所有编辑。
TEST_F(DrawingRecorder, BindsExistingObjectsWithoutSourceHandlesAndRollsBackLateErrors)
{
    auto &s = window.current()->session;
    s.execute("CIRCLE 0,0 5");
    s.select({s.model().entities.begin()->first}, false, false);
    s.startRecording();
    s.execute("LAYER 成品'孔");
    s.execute("LINE 1,2 10,2");
    s.execute("MOVE 8,-3");
    s.execute("CHPROP 成品'孔");
    s.execute("RADIUS 7");
    DrawingTemplate job(window.scripts, s.stopRecording());
    ASSERT_EQ(job.targets().size(), 1);
    EXPECT_FALSE(job.source().contains("doc.entity("));
    window.addDrawing();
    auto *dest = window.current();
    auto &other = dest->session;
    other.execute("LINE 4,5 5,5");
    const auto untouched = other.model();
    EXPECT_THROW(job.play(*dest), std::runtime_error);
    other.select({other.model().entities.begin()->first}, false, false);
    EXPECT_THROW(job.play(*dest), std::runtime_error);
    EXPECT_EQ(firstDifference(untouched, other.model()), "");
    other.execute("LAYER 保护");
    other.execute("CIRCLE 30,40 1");
    const auto target = other.model().entities.rbegin()->first;
    other.select({target}, false, false);
    other.execute("LAYLOCK 保护");
    const auto before = other.model();
    const auto revision = other.revision();
    EXPECT_THROW(job.play(*dest), std::runtime_error);
    EXPECT_EQ(firstDifference(before, other.model()), "");
    EXPECT_EQ(other.revision(), revision);
    EXPECT_FALSE(job.validated());
    other.execute("LAYUNLOCK 保护");
    const auto ready = other.model();
    job.play(*dest);
    const auto &edited = other.model().entities.at(target);
    EXPECT_EQ(edited.layer, L"成品'孔");
    const auto &circle = std::get<Circle>(edited.geometry);
    EXPECT_EQ(circle.center.x, 38);
    EXPECT_EQ(circle.center.y, 37);
    EXPECT_EQ(circle.radius, 7);
    other.execute("UNDO");
    EXPECT_EQ(firstDifference(ready, other.model()), "");
}

/// 验证副本操作产生的局部引用，以及同类选集要求明确映射顺序。
TEST_F(DrawingRecorder, LocalReferencesFollowCopiesAndAmbiguousSelectionNeedsExplicitOrder)
{
    auto *page = window.current();
    auto &s = page->session;
    s.startRecording();
    s.execute("LINE 0,0 15,0");
    s.select({s.model().entities.begin()->first}, false, false);
    s.execute("MOVE 5,2");
    s.execute("COPY 0,30");
    s.select({s.model().entities.rbegin()->first}, false, false);
    s.execute("LAYER 副本");
    s.execute("CHPROP 副本");
    s.execute("ROTATE 5,32 90");
    DrawingTemplate copies(window.scripts, s.stopRecording());
    EXPECT_TRUE(copies.targets().isEmpty());
    EXPECT_TRUE(copies.source().contains("copy_1.layer"));
    window.addDrawing();
    copies.play(*window.current());
    EXPECT_EQ(firstDifference(byCreationOrder(s.model()), byCreationOrder(window.current()->session.model())), "");

    s.startRecording();
    s.select({s.model().entities.begin()->first}, false, false);
    s.execute("MOVE 1,0");
    s.select({s.model().entities.rbegin()->first}, false, false);
    s.execute("MOVE 0,2");
    DrawingTemplate pair(window.scripts, s.stopRecording());
    ASSERT_TRUE(pair.ambiguous());
    auto &other = window.current()->session;
    const auto first = other.model().entities.begin()->first, second = other.model().entities.rbegin()->first;
    other.select({first, second}, false, false);
    const auto initial = other.model();
    EXPECT_THROW(pair.play(*window.current()), std::runtime_error);
    EXPECT_THROW(pair.play(*window.current(), {0, 0}), std::runtime_error);
    EXPECT_THROW(pair.play(*window.current(), {-1, 0}), std::runtime_error);
    EXPECT_EQ(firstDifference(initial, other.model()), "");
    pair.play(*window.current(), {1, 0});
    EXPECT_EQ(std::get<Line>(other.model().entities.at(first).geometry).start.y, 4);
    EXPECT_EQ(std::get<Line>(other.model().entities.at(second).geometry).start.x, 6);
}

/// 验证桌面命令可被录制，参数有效且回放成功后才可发布。
TEST_F(DrawingRecorder, RecordsThroughDesktopAndValidatesParametersBeforeEnablingPublication)
{
    auto *page = window.current();
    auto *rec = start();
    page->execute("LAYER 外框");
    page->execute("RECTANG 0,0 120,80");
    page->execute("ZOOM_EXTENTS");
    page->execute("LAYER 安装孔");
    for (const auto *center : {"12,12", "108,12", "12,68", "108,68"})
        page->execute(QString("CIRCLE %1 5").arg(center));
    ASSERT_EQ(page->session.recordedCount(), 7u);
    QApplication::processEvents();
    ASSERT_TRUE(window.grab().save("drawing-recording.png"));

    window.addDrawing();
    window.current()->execute("LINE 0,0 5,6");
    EXPECT_FALSE(window.current()->session.recording());
    EXPECT_TRUE(button("rec.indicator")->text().contains("暂停"));
    button("rec.indicator")->click();
    ASSERT_FALSE(page->session.recording());
    ASSERT_TRUE(rec->isVisible());
    auto *preview = rec->findChild<QPlainTextEdit *>("rec.preview");
    ASSERT_TRUE(preview && preview->isReadOnly());
    auto code = preview->toPlainText();
    EXPECT_FALSE(code.contains("cad.draw.line"));
    EXPECT_EQ(code.count("cad.draw.circle"), 4);
    QTest::keyClick(preview, Qt::Key_Return, Qt::ControlModifier);
    EXPECT_EQ(preview->toPlainText(), code);
    // 按对象名查找录制器的参数输入框。
    // 参数 id 为录制器字段的对象名后缀。
    auto field = [&](const char *id) { return rec->findChild<QLineEdit *>(QString("rec.") + id); };
    ASSERT_TRUE(field("insert_x") && field("insert_y") && field("length") && field("height"));
    EXPECT_FALSE(field("diameter"));
    field("length")->setText("0");
    EXPECT_TRUE(preview->toPlainText().isEmpty());
    EXPECT_FALSE(button("recPlay")->isEnabled());
    EXPECT_FALSE(button("rec.save")->isEnabled());
    button("rec.reset")->click();
    EXPECT_EQ(preview->toPlainText(), code);
    field("length")->setText("180");
    field("insert_x")->setText("40");
    field("command")->setText("PLATE4");
    EXPECT_TRUE(preview->toPlainText().contains("length=180"));
    EXPECT_FALSE(button("rec.publish")->isEnabled());
    button("rec.fresh")->click();
    auto &session = window.current()->session;
    ASSERT_EQ(session.model().entities.size(), 5u);
    EXPECT_EQ(std::get<Circle>(session.model().entities.rbegin()->second.geometry).radius, 5);
    EXPECT_EQ(std::get<Polyline>(session.model().entities.begin()->second.geometry).points[2].x, 220);
    EXPECT_TRUE(button("rec.publish")->isEnabled());
    QApplication::processEvents();
    ASSERT_TRUE(rec->grab().save("drawing-recorder.png"));
    button("rec.operations")->click();
    EXPECT_EQ(preview->textCursor().selectedText(), "with doc.transaction(");
    ASSERT_TRUE(rec->grab().save("drawing-source.png"));
    button("rec.back")->click();
    EXPECT_FALSE(rec->isVisible());
    window.findChild<QAction *>("action.recorder")->trigger();
    EXPECT_TRUE(button("rec.publish")->isEnabled());
    field("insert_y")->setText("45");
    EXPECT_FALSE(button("rec.publish")->isEnabled());
    window.current()->execute("UNDO");
    EXPECT_TRUE(session.model().entities.empty());
    EXPECT_EQ(field("insert_y")->text(), "45");
}

/// 验证鼠标输入可录制，用户可撤销不支持的步骤再结束。
TEST_F(DrawingRecorder, MouseInputAndUnsupportedStepsCanBeCorrectedBeforeStopping)
{
    auto *page = window.current();
    page->execute("LINE 0,0 100,0");
    page->execute("ZOOM_EXTENTS");
    auto *rec = start();
    page->execute("LAYER 轮廓");
    page->execute("LINE");
    for (const int x : {0, 100})
        QTest::mouseClick(page, Qt::LeftButton, Qt::NoModifier, (page->view.project({double(x), 0}) / page->devicePixelRatioF()).toPoint());
    ASSERT_EQ(page->session.recordedCount(), 2u);
    page->execute("LAYLOCK 轮廓");
    button("rec.indicator")->click();
    ASSERT_TRUE(page->session.recording());
    EXPECT_TRUE(rec->findChild<QLabel *>("rec.notice")->text().contains("暂不支持"));
    page->execute("UNDO");
    button("recStop")->click();
    ASSERT_FALSE(page->session.recording());
    button("rec.fresh")->click();
    const auto &model = window.current()->session.model();
    ASSERT_EQ(model.entities.size(), 1u);
    EXPECT_EQ(model.entities.begin()->second.layer, L"轮廓");
    EXPECT_EQ(std::get<Line>(model.entities.begin()->second.geometry).end.x, 100);
}

/// 验证选集变化重建目标绑定，关闭源图后脚本仍可使用。
TEST_F(DrawingRecorder, RebindsRolesOnSelectionChangeAndKeepsScriptWhenSourceCloses)
{
    auto *page = window.current();
    page->execute("CIRCLE 0,0 3");
    page->execute("CIRCLE 10,0 3");
    auto *rec = start();
    auto &s = page->session;
    s.select({s.model().entities.begin()->first}, false, false);
    page->execute("MOVE 1,0");
    s.select({s.model().entities.rbegin()->first}, false, false);
    page->execute("MOVE 0,2");
    QTimer answer;
    auto choice = QMessageBox::Cancel;
    QObject::connect(&answer, &QTimer::timeout, &window,
                     // 等待放弃录制的确认框进入模态状态，再按预设决定点击按钮。
                     [&]
                     {
                         if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                         {
                             box->setAttribute(Qt::WA_DontShowOnScreen);
                             box->button(choice)->click();
                         }
                     });
    answer.start(15);
    auto *close = window.findChild<QAction *>("action.close");
    close->trigger();
    EXPECT_TRUE(window.current() == page && s.recording());
    choice = QMessageBox::Discard;
    close->trigger();
    answer.stop();
    ASSERT_FALSE(window.current());
    ASSERT_TRUE(rec->isVisible());
    EXPECT_FALSE(button("rec.fresh")->isEnabled());
    window.addDrawing();
    page = window.current();
    page->execute("CIRCLE 2,0 4");
    page->execute("CIRCLE 20,0 2");
    auto &dest = page->session;
    auto first = dest.model().entities.begin()->first, second = dest.model().entities.rbegin()->first;
    // 在指定回放角色的下拉框中选择目标。
    // 参数 role 为目标角色标识，index 为要选中的下拉项索引。
    auto choose = [&](int role, int index) { rec->findChild<QComboBox *>(QString("rec.target_%1").arg(role))->setCurrentIndex(index); };
    dest.select({first, second}, false, false);
    page->changed();
    choose(1, 2);
    choose(2, 2);
    EXPECT_FALSE(button("recPlay")->isEnabled());
    choose(2, 1);
    QApplication::processEvents();
    ASSERT_TRUE(rec->grab().save("drawing-targets.png"));
    EXPECT_TRUE(button("recPlay")->isEnabled());
    dest.select({first}, false, false);
    page->changed();
    EXPECT_FALSE(button("recPlay")->isEnabled());
    dest.select({first, second}, false, false);
    page->changed();
    choose(1, 2);
    choose(2, 1);
    button("recPlay")->click();
    EXPECT_EQ(std::get<Circle>(dest.model().entities.at(first).geometry).center.y, 2);
    EXPECT_EQ(std::get<Circle>(dest.model().entities.at(second).geometry).center.x, 21);
}

/// 验证自动匹配仅考虑要求的实体类型，并能回放脚本写入。
TEST_F(DrawingRecorder, AutoMatchesOnlyTheRequestedTypeAndReplaysScriptedEdits)
{
    auto *page = window.current();
    page->execute("CIRCLE 0,0 4");
    page->session.select({page->session.model().entities.begin()->first}, false, false);
    auto *rec = start();
    window.scripts.console(*page, R"PY(
with cad.context.active_document.transaction("调整"):
    cad.ops.execute("MOVE", delta=(3, 5))
    cad.draw.arc((1, 0), (0, 1), (-1, 0))
    cad.draw.polyline([(0,0), (1,0), (2,2)])
)PY",
                           true);
    EXPECT_EQ(page->session.recordedCount(), 1u);
    button("rec.indicator")->click();
    ASSERT_FALSE(page->session.recording());
    EXPECT_FALSE(rec->findChild<QLineEdit *>("rec.length"));
    window.addDrawing();
    auto *dest = window.current();
    dest->execute("LINE 0,0 8,9");
    auto &s = dest->session;
    s.select({s.model().entities.begin()->first}, false, false);
    dest->changed();
    EXPECT_FALSE(button("recPlay")->isEnabled());
    dest->execute("CIRCLE 20,30 8");
    auto id = s.model().entities.rbegin()->first;
    s.select({id}, false, false);
    dest->changed();
    EXPECT_TRUE(button("recPlay")->isEnabled());
    const auto original = s.model();
    button("recPlay")->click();
    ASSERT_EQ(s.model().entities.size(), 4u);
    const auto &circle = std::get<Circle>(s.model().entities.at(id).geometry);
    EXPECT_EQ(circle.center.x, 23);
    EXPECT_EQ(circle.center.y, 35);
    EXPECT_EQ(circle.radius, 8);
    dest->execute("UNDO");
    EXPECT_EQ(firstDifference(original, s.model()), "");
}
} // namespace agentcad
