#pragma once
class QApplication;

namespace agentcad::ui
{
// 主程序和界面测试共用桌面样式及高分屏设置。
/// 在应用创建前启用 Qt 高 DPI 缩放和图标处理。
void enableHighDpi();
/// 为整个桌面应用设置主题、字体和颜色。
/// @param app 要配置的 Qt 应用。
void configureDesktop(QApplication &app);
} // namespace agentcad::ui
