// How geometry is drawn, whatever draws it.
#include "Graphics.h"

#include "Core.h"
#include "Walls.h"

#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>

namespace graphics {

Qt::PenStyle penStyle(const QString &line)
{
    if (line == "dash")
        return Qt::DashLine;
    if (line == "dot")
        return Qt::DotLine;
    if (line == "dash-dot")
        return Qt::DashDotLine;
    if (line == "dash-dot-dot")
        return Qt::DashDotDotLine;
    return Qt::SolidLine;
}

void drawPoint(QPainter &p, QPointF c, const QString &symbol, double size,
               const QColor &color, double width)
{
    const double h = size / 2;
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(color, width));
    if (symbol == "dot" || symbol == "big-dot") {
        // A small dot is a third of the size, a big one all of it.
        const double r = symbol == "dot" ? std::max(1.0, size / 6) : h;
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawEllipse(c, r, r);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(color, width)); // for the name next to it
    } else if (symbol == "circle") {
        p.drawEllipse(c, h, h);
    } else if (symbol == "square") {
        p.drawRect(QRectF(c.x() - h, c.y() - h, size, size));
    } else if (symbol == "plus") {
        p.drawLine(c + QPointF(-h, 0), c + QPointF(h, 0));
        p.drawLine(c + QPointF(0, -h), c + QPointF(0, h));
    } else { // a cross
        drawCross(p, c, h);
    }
}

void drawArc(QPainter &p, QPointF c, double r, double start, double sweep)
{
    const QRectF box(c.x() - r, c.y() - r, 2 * r, 2 * r);
    QPainterPath path;
    path.arcMoveTo(box, start);
    path.arcTo(box, start, sweep);
    p.drawPath(path);
}

void drawCross(QPainter &p, QPointF c, double h)
{
    p.drawLine(c + QPointF(-h, -h), c + QPointF(h, h));
    p.drawLine(c + QPointF(-h, h), c + QPointF(h, -h));
}

std::optional<QPointF> entry(QPointF from, QPointF to, const QRectF &box)
{
    // Liang-Barsky: the stretch of the segment on the inner side of each
    // of the box's edges.
    const QPointF d = to - from;
    double enter = 0, leave = 1;
    auto clip = [&](double q, double r) {
        if (std::abs(q) < 1e-12)
            return r >= 0;
        const double t = r / q;
        if (q < 0)
            enter = std::max(enter, t);
        else
            leave = std::min(leave, t);
        return enter <= leave;
    };
    if (clip(-d.x(), from.x() - box.left()) &&
        clip(d.x(), box.right() - from.x()) &&
        clip(-d.y(), from.y() - box.top()) &&
        clip(d.y(), box.bottom() - from.y()))
        return from + d * enter;
    return std::nullopt;
}

} // namespace graphics

std::optional<QRectF> shapesExtent(const std::vector<const Shape *> &shapes)
{
    double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300;
    auto add = [&](QPointF p) {
        x0 = std::min(x0, p.x());
        y0 = std::min(y0, p.y());
        x1 = std::max(x1, p.x());
        y1 = std::max(y1, p.y());
    };
    for (const Shape *s : shapes) {
        switch (s->kind) {
        case Shape::Kind::Point:
            add(s->a);
            break;
        case Shape::Kind::Line:
            add(s->a);
            add(s->b);
            break;
        case Shape::Kind::Circle:
        case Shape::Kind::Arc:
            add(s->a - QPointF(s->radius, s->radius));
            add(s->a + QPointF(s->radius, s->radius));
            break;
        default:
            // A wall, or an opening with its door.
            for (const QPolygonF &a : s->areas)
                for (QPointF p : a)
                    add(p);
            for (const QPolygonF &l : walls::symbol(*s))
                for (QPointF p : l)
                    add(p);
            break;
        }
    }
    if (x0 > x1)
        return std::nullopt;
    return QRectF(QPointF(x0, y0), QPointF(x1, y1));
}
