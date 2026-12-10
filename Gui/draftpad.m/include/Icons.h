/// @file Icons.h
/// Icons drawn in code: one pictogram per feature type and per tool.
#pragma once

#include <QIcon>
#include <QString>

#include <map>
#include <vector>

/// The color of an icon: geometry dark, the frame red, constraints
/// green, orange when fully constrained, deep red when over-constrained,
/// annotations gray.
enum class IconStyle { Geometry, Frame, Constraint, Full, Over, Annotation };

/// The icon of a feature type ("line", "distance") or a tool
/// ("lengthNote", "xy"), in the color of its kind.
QIcon dpIcon(const QString &key, IconStyle style);
/// Every icon's name, drawn or taken from Tabler.
QStringList iconNames();
/// The style of a feature, from its role.
IconStyle iconStyleOf(const QString &role);

/// The icons taken from Tabler Icons: SVG path data in a 24 by 24 box,
/// by our name (TablerIcons.cpp, generated).
const std::map<QString, std::vector<const char *>> &tablerIcons();

class QPainterPath;
/// An SVG path's data as a painter path; arcs become Bézier curves.
QPainterPath svgPath(const char *d);
