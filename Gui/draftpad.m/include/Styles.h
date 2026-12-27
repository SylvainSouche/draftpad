/// @file Styles.h
/// The default styles: how each kind of entity is drawn when its own
/// graphics do not say, on the screen and in print. The user's, kept
/// between sessions (QSettings), and edited in View > Styles.
#pragma once

#include <QColor>
#include <QFont>
#include <QIcon>
#include <QString>

#include <array>
#include <cstddef>
#include <functional>
#include <utility>
#include <vector>

class QWidget;
struct Shape;

// @impl 0f87-6b22-5a9a-6a83
/// The kinds of entity with a style of their own.
enum class Entity {
    Point,
    Line,
    Circle,
    Arc,
    Wall,         ///< Its outline, and a fill.
    Door,
    Window,
    Construction, ///< Any of the above, as construction geometry.
    Guide,        ///< The screen only: guides are not printed.
    Annotation,
    Constraint,
    ConstraintFull, ///< The screen only, its color only: no degree of
                    ///< freedom left.
    ConstraintOver  ///< The same: the constraints cannot all hold.
};
inline constexpr std::size_t kEntities = 13;

/// Where a style is for. Sizes are in pixels on the screen, in
/// millimeters in print.
enum class Medium { Screen, Print };

/// How a kind of entity is drawn.
struct EntityStyle {
    QColor color;
    QString line;     ///< "solid", "dash"..., see graphics::penStyle.
    double width = 1;
    QString point;    ///< A point's symbol, see graphics::drawPoint.
    double size = 0;  ///< A point symbol's.
    // A note's text, a point's name.
    QString font = {}; ///< Its family; empty, the interface's.
    double text = 0;   ///< Its height; 0, the interface's.
    QColor fill = {};  ///< What is inside a wall.
    bool operator==(const EntityStyle &) const = default;
};

/// The style of each kind of entity, on the screen and in print.
struct Styles {
    std::array<EntityStyle, kEntities> screen, print;

    /// The built-in look.
    Styles();
    /// The styles in use.
    static Styles &current();
    /// Reads the saved styles; writes those that are not the built-in
    /// look.
    void load();
    void save() const;

    std::array<EntityStyle, kEntities> &of(Medium m)
    {
        return m == Medium::Screen ? screen : print;
    }
    const EntityStyle &of(Medium m, Entity e) const
    {
        return (m == Medium::Screen ? screen : print)[std::size_t(e)];
    }
};

/// The fields an entity's style has in a medium.
struct StyleFields {
    bool shown = true; ///< Drawn at all there.
    bool line = false; ///< Pattern and width, not only a color.
    bool pattern = false;
    bool point = false;
    bool text = false; ///< Font and height.
    bool fill = false;
};
StyleFields fieldsOf(Medium m, Entity e);

/// The entity a geometry feature or a guide is drawn as.
Entity entityOf(const Shape &s);

namespace graphics {

using Choices = std::vector<std::pair<const char *, const char *>>;
/// The line patterns and the point symbols, with what each is called
/// (to translate in the "MainWindow" context); first "", the default.
const Choices &lineChoices();
const Choices &pointChoices();
/// A list's picture of a line pattern or a point symbol.
QIcon choiceIcon(bool point, const QString &value);
/// The font of a style's text, its height in the painter's units;
/// `base` for what the style does not say.
QFont textFont(const EntityStyle &s, const QFont &base);

} // namespace graphics

/// The Styles dialog. What is changed is current at once, changed()
/// being called to show it; cancelled, it is as it was. Returns whether
/// it was accepted, and saved.
bool editStyles(QWidget *parent, const std::function<void()> &changed);
