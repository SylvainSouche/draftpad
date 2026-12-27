/// @file StyleFields.h
/// What the styles and their dialog share: how an entity and a medium
/// are called, and the limits of their numbers.
#pragma once

#include "Styles.h"

#include <QCoreApplication>

#include <algorithm>
#include <array>

namespace styling {

/// The kinds of entity, as saved and as called in the dialog.
struct EntityName {
    const char *key, *label;
};
inline const std::array<EntityName, kEntities> kNames = {{
    {"point", QT_TRANSLATE_NOOP("Styles", "Points")},
    {"line", QT_TRANSLATE_NOOP("Styles", "Lines")},
    {"circle", QT_TRANSLATE_NOOP("Styles", "Circles")},
    {"arc", QT_TRANSLATE_NOOP("Styles", "Arcs")},
    {"wall", QT_TRANSLATE_NOOP("Styles", "Walls")},
    {"door", QT_TRANSLATE_NOOP("Styles", "Doors")},
    {"window", QT_TRANSLATE_NOOP("Styles", "Windows")},
    {"construction", QT_TRANSLATE_NOOP("Styles", "Construction geometry")},
    {"guide", QT_TRANSLATE_NOOP("Styles", "Guides")},
    {"annotation", QT_TRANSLATE_NOOP("Styles", "Annotations")},
    {"constraint", QT_TRANSLATE_NOOP("Styles", "Constraints")},
    {"constraintFull",
     QT_TRANSLATE_NOOP("Styles", "Constraints, fully constrained")},
    {"constraintOver",
     QT_TRANSLATE_NOOP("Styles", "Constraints, over-constrained")},
}};

inline QString tr(const char *text)
{
    return QCoreApplication::translate("Styles", text);
}

inline const char *mediumKey(Medium m)
{
    return m == Medium::Screen ? "screen" : "print";
}

/// The limits of a width or a size, as typed and as read.
struct Range {
    double least, most, step;
    int decimals;
};
inline Range widthRange(Medium m)
{
    return m == Medium::Screen ? Range{0.5, 20, 0.5, 1}
                               : Range{0.05, 5, 0.05, 2};
}
inline Range sizeRange(Medium m)
{
    return m == Medium::Screen ? Range{2, 100, 1, 0}
                               : Range{0.5, 50, 0.25, 2};
}
inline Range textRange(Medium m)
{
    return m == Medium::Screen ? Range{6, 72, 1, 0} : Range{1, 25, 0.25, 2};
}

/// Whether a value is one of the choices of the dialog.
inline bool offered(const graphics::Choices &choices, const QString &value)
{
    return value != "svg" && !value.isEmpty() &&
           std::any_of(choices.begin(), choices.end(),
                       [&](const auto &c) { return value == c.first; });
}

} // namespace styling
