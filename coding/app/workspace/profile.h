#pragma once
#include <QDir>
#include <QFileInfo>

namespace pythonoda
{
// 配置路径参与凭据匹配。升级时沿用旧工作区，避免迁移密钥、移动恢复图或覆盖用户设置。
// 按发布时间从新到旧查找。旧名称只用于定位已经存在的目录与对应的 Windows 凭据。
inline constexpr const char *legacyProfileNames[] = {"Agent-ODA", "PythonOda"};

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
    const QDir parent = QFileInfo(current.absolutePath()).dir();
    for (const char *name : legacyProfileNames)
    {
        const QDir legacy(parent.filePath(QString::fromLatin1(name)));
        if (hasProfile(legacy))
            return legacy;
    }
    return current;
}
} // namespace pythonoda
