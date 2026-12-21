#pragma once
#include <QDir>
#include <QFileInfo>

namespace agentcad
{
// 配置路径参与凭据匹配。升级时沿用旧工作区，避免迁移密钥、移动恢复图或覆盖用户设置。
// 按发布时间从新到旧查找。旧名称只用于定位已经存在的目录与对应的 Windows 凭据。
inline constexpr const char *legacyProfileNames[] = {"Agent-ODA", "PythonOda"};

/// 查找现有工作区配置目录，并为新配置选取目录。
/// @param appDataPath Qt 提供的应用本地数据路径。
inline QDir workspaceProfile(const QString &appDataPath)
{
    const QDir current(appDataPath);
    // 检查指定目录是否有工作区设置或可恢复的图纸目录。
    // 参数 dir 为候选配置目录。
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
} // namespace agentcad
