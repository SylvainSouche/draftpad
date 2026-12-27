/// @file Graphics.h
/// How geometry is drawn: pens and point symbols, in the view and in the
/// editor's lists, and the marks the view has at fixed places.
#pragma once

#include <QColor>
#include <QPointF>
#include <QRectF>
#include <QString>

#include <optional>
#include <vector>

class QPainter;
struct Shape;

// @impl 0f87-6b1c-26e7-7408
namespace graphics {

/// The pen pattern of a line setting ("dash"...); solid by default.
Qt::PenStyle penStyle(const QString &line);

/// Draws a point symbol ("cross", "plus", "dot", "big-dot", "circle",
/// "square") of a size, centered at c, its strokes width wide.
void drawPoint(QPainter &p, QPointF c, const QString &symbol, double size,
               const QColor &color, double width);

/// Draws an arc of a circle on the surface: angles in degrees,
/// counterclockwise.
void drawArc(QPainter &p, QPointF center, double radius, double start,
             double sweep);

/// Where a segment enters a box; none when it misses it.
std::optional<QPointF> entry(QPointF from, QPointF to, const QRectF &box);

/// Draws a cross, a snap to a crossing or a place where something is cut.
void drawCross(QPainter &p, QPointF center, double half);

} // namespace graphics

/// The sizes and places, in pixels, of what the view shows that is not
/// the drawing.
namespace marks {

constexpr double kRuler = 20;     ///< A ruler's width.
constexpr double kOriginArm = 40; ///< The arms of the origin reference.
constexpr double kPick = 8;       ///< How near a click takes a feature.
/// The axis overlay: its origin from the lower-left corner, past the
/// ruler, and the length of its arms.
constexpr double kAxisInset = 34, kAxisArm = 38;

/// The origin of the axis overlay, in a view of some height.
inline QPointF axisOrigin(double height)
{
    return {kRuler + kAxisInset, height - kAxisInset};
}

/// Whether a place is on a ruler.
inline bool inRuler(QPointF s) { return s.x() < kRuler || s.y() < kRuler; }

} // namespace marks

/// The box of shapes, in drawing units: points, segments, circles and
/// arcs; none when there is nothing to frame.
std::optional<QRectF> shapesExtent(const std::vector<const Shape *> &shapes);
