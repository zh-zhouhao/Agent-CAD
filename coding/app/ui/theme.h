#pragma once
class QApplication;

namespace pythonoda::ui
{
// 主程序和界面测试共用桌面样式及高分屏设置。
void enableHighDpi();
void configureDesktop(QApplication &app);
} // namespace pythonoda::ui
