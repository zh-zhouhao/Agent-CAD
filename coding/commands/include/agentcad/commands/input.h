#pragma once
#include <QStringList>
#include <agentcad/core/edit.h>
#include <set>

namespace agentcad::input
{
double number(const QString &text);
Point3d point(const QString &text);
Point3d spatialPoint(const QString &text);
std::optional<ViewAngles> viewPreset(const QString &name);
std::optional<Edit> modeling(const QStringList &parts, const std::set<Handle> &selection, const std::wstring &layer);
} // namespace agentcad::input
