// Icons drawn in code: one pictogram per feature type and per tool.
#pragma once

#include <QIcon>
#include <QString>

enum class IconStyle { Geometry, Constraint, Annotation };

/// The icon of a feature type ("line", "distance") or a tool
/// ("lengthNote", "xy"), in the color of its kind.
QIcon dpIcon(const QString &key, IconStyle style);
/// The style of a feature, from its role.
IconStyle iconStyleOf(const QString &role);
