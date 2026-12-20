#include "workspace.h"
#include <QApplication>
#include <QMessageBox>
#include <QStandardPaths>
#include <QStyleFactory>

int main(int argc, char **argv)
{
    QApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    QApplication app(argc, argv);
    QApplication::setApplicationName("PythonOda");
    QApplication::setStyle(QStyleFactory::create("Fusion"));
    app.setFont(QFont("Microsoft YaHei UI", 10));
    const bool check = app.arguments().value(1) == "--check-startup";
    try
    {
        pythonoda::oda::Runtime runtime;
        pythonoda::Workspace window(runtime);
        if (check)
            window.setAttribute(Qt::WA_DontShowOnScreen);
        else
            window.loadPreferences(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/workspace.ini");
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
        window.offerRecovery();
        return app.exec();
    }
    catch (const std::exception &error)
    {
        if (check)
            return 1;
        QMessageBox::critical(nullptr, "PythonOda 启动失败", QString::fromUtf8(error.what()));
        return 1;
    }
}
