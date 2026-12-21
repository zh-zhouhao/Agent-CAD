#pragma once
#include "recording/drawing_template.h"
#include <QPointer>
#include <QWidget>
#include <functional>

class QLabel;
class QPushButton;
class QComboBox;
class QLineEdit;
class QPlainTextEdit;
class QFormLayout;

namespace agentcad
{
class Workspace;

class RecordingWindow final : public QWidget
{
public:
    /// 搭建绘图录制、模板参数、回放验证和导出界面。
    /// @param host 提供图纸和脚本服务的工作区。
    explicit RecordingWindow(Workspace &host);
    /// 显示录制窗口并同步当前图纸状态。
    void present();
    /// 同步录制源图、目标图、选集及其修订。
    void sync();
    /// 图纸关闭前处理与该画布关联的活动录制。
    /// @param page 准备关闭的画布。
    bool releaseDrawing(Canvas *page);
    /// 关闭工作区前确认如何处理活动录制。
    bool confirmExit();

private:
    /// 在当前图纸上启动录制，并显示状态栏指示。
    void start();
    /// 尝试把有效录制转换为脚本模板，转换成功后停止录制。
    bool finish();
    /// 从模板重新建立参数字段并刷新预览。
    void resetParameters();
    /// 读取模板参数，更新生成源码、反馈和验证状态。
    void updatePreview();
    /// 根据当前选集和模板要求重建回放对象绑定控件。
    void updateTargets();
    /// 按录制、目标匹配和回放验证状态更新操作按钮。
    void updateButtons();
    /// 在当前图纸或新图中运行当前模板，成功后更新取景。
    /// @param fresh 是否为回放新建图纸。
    void play(bool fresh);
    /// 让用户选择路径并导出当前模板的 Python 源码。
    void saveScript();
    /// 让用户选择目录并发布已验证模板的插件文件。
    void publish();
    /// 在录制窗口报告成功提示或错误。
    /// @param message 显示文本。
    /// @param error 是否以错误样式显示。
    void report(const QString &message, bool error = false);
    /// 执行录制窗口操作，统一展示异常并报告成功与否。
    /// @param task 要执行的录制相关回调。
    bool attempt(const std::function<void()> &task);
    Workspace &host_;
    QPointer<Canvas> source_, bound_;
    std::unique_ptr<DrawingTemplate> product_;
    QString summary_, exported_, manifest_;
    bool valid_ = false;
    std::set<Handle> selection_;
    std::size_t revision_ = 0;
    QMap<QString, QLineEdit *> fields_;
    QList<QComboBox *> choices_;
    QLabel *hint_, *state_, *destination_, *notice_, *binding_, *validation_;
    QPushButton *start_, *stop_, *cancel_, *indicator_, *reset_, *play_, *fresh_, *save_, *publish_, *load_;
    QLineEdit *command_;
    QFormLayout *parameters_, *targets_;
    QPlainTextEdit *preview_;
};
} // namespace agentcad
