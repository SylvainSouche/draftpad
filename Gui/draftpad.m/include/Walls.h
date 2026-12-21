/// @file Walls.h
/// How walls are drawn, together, as one outline; and the doors and
/// windows in them.
#pragma once

#include <QLineF>
#include <QPolygonF>
#include <QString>

#include <optional>
#include <string>
#include <utility>
#include <vector>

class QWidget;
struct Shape;

namespace walls {

// @impl 0f87-6b22-88ef-7110
/// What is left of each wall's outline once they are joined: the sides
/// that have no other wall right behind them. The walls are given as
/// polygons, counterclockwise in drawing units; so is the answer, a list
/// of lines for each.
std::vector<std::vector<QLineF>> joined(const std::vector<QPolygonF> &walls);

/// Whether a place is inside a polygon.
bool inside(const QPolygonF &polygon, QPointF p);

/// A width, as typed ("20 cm"), and a side: "center", "left", "right".
struct Settings {
    QString width, side;
};
/// Asks for them, starting from those given; none when cancelled. `unit`
/// is the drawing's, for a width without one.
std::optional<Settings> ask(QWidget *parent, const Settings &from,
                            const QString &unit);

/// The sides, with what each is called.
std::vector<std::pair<QString, QString>> sides();

// @impl 0f87-6b23-d30e-854b
/// What a door (its leaf and the arc it swings) or a window (the faces
/// and the glass) is drawn as, in drawing units: lines through points.
/// `area` is the opening's, from its start on the wall's right, round
/// counterclockwise; nothing for a plain opening.
std::vector<QPolygonF> symbol(const std::string &kind, const QPolygonF &area,
                              const std::string &hinge,
                              const std::string &swing);
std::vector<QPolygonF> symbol(const Shape &opening);

/// Asks for the width of an opening, a door or a window; empty when
/// cancelled.
QString askOpening(QWidget *parent, const std::string &kind,
                   const QString &width, const QString &unit);

/// The values of an opening's property ("kind", "from", "hinge",
/// "swing"), with what each is called; none for another one.
std::vector<std::pair<QString, QString>> choices(const std::string &key);

} // namespace walls
