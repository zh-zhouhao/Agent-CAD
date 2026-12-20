#pragma once
#include <QStringList>
#include <pythonoda/oda/drawing.h>
#include <set>

namespace pythonoda::input
{
double number(const QString &text);
Point3d point(const QString &text);
Point3d spatialPoint(const QString &text);
std::optional<ViewAngles> viewPreset(const QString &name);
std::optional<oda::Edit> modeling(const QStringList &parts, const std::set<Handle> &selection, const std::wstring &layer);
} // namespace pythonoda::input
