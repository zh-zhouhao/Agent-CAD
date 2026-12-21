#include "ui/theme.h"
#include "workspace/profile.h"
#include "workspace/workspace.h"
#include <QApplication>
#include <QMessageBox>
#include <QScreen>
#include <QStandardPaths>
#include <cstdio>

/// 初始化桌面应用和工作区、打开图纸并进入 Qt 事件循环。
/// @param argc 命令行参数数量。
/// @param argv 命令行参数数组。
int main(int argc, char **argv)
{
    agentcad::ui::enableHighDpi();
    QApplication app(argc, argv);
    QApplication::setApplicationName(CAD_PRODUCT_NAME);
    agentcad::ui::configureDesktop(app);
    const bool check = app.arguments().value(1) == "--check-startup";
    try
    {
        const auto profile = agentcad::workspaceProfile(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation));
        agentcad::Workspace window(profile.filePath("recovery"));
        // 初次启动为标题栏和任务栏留出空间。已有工作区由 restoreGeometry 按显示器恢复。
        if (const auto *screen = app.primaryScreen())
            window.resize(window.size().boundedTo(screen->availableGeometry().size() - QSize(32, 64)));
        // 自检走正常的开图和绘制入口，跳过个人配置与恢复提示，便于自动测试。
        if (check)
            window.setAttribute(Qt::WA_DontShowOnScreen);
        else
            window.loadPreferences(profile.filePath("workspace.ini"));
        const auto args = app.arguments().mid(check ? 2 : 1);
        for (const auto &file : args)
        {
            try
            {
                window.addDrawing(file);
            }
            catch (const std::exception &error)
            {
                if (check)
                    return 2;
                QMessageBox::warning(&window, "无法打开图纸", QString::fromUtf8(error.what()));
            }
        }
        if (!window.current())
            window.addDrawing();
        window.show();
        if (check)
        {
            QApplication::processEvents();
            return window.current()->ready() ? 0 : 3;
        }
        // 恢复提示会开对话框并可能再添加图纸，先让主窗口和首张画布完成显示。
        window.offerRecovery();
        return app.exec();
    }
    catch (const std::exception &error)
    {
        if (check)
        {
            std::fprintf(stderr, "%s\n", error.what());
            return 1;
        }
        QMessageBox::critical(nullptr, QApplication::applicationName() + " 启动失败", QString::fromUtf8(error.what()));
        return 1;
    }
}
