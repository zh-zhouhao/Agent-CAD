#pragma once
#include <QDir>
#include <QFileInfo>

namespace pythonoda
{
// 配置路径参与凭据匹配。升级时沿用旧工作区，避免迁移密钥、移动恢复图或覆盖用户设置。
inline constexpr char legacyProfileName[] = "PythonOda";

inline QDir workspaceProfile(const QString &appDataPath)
{
    const QDir current(appDataPath);
    const auto hasProfile = [](const QDir &dir)
    {
        return QFileInfo(dir.filePath("workspace.ini")).isFile() ||
               !QDir(dir.filePath("recovery")).entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks).isEmpty();
    };
    if (hasProfile(current))
        return current;
    const QDir legacy(QFileInfo(current.absolutePath()).dir().filePath(legacyProfileName));
    return hasProfile(legacy) ? legacy : current;
}
} // namespace pythonoda
