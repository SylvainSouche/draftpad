/// @file Plane.h
/// Small helpers of plane geometry on QPointF, and how numbers are
/// written on the screen.
#pragma once

#include <QPointF>
#include <QString>

#include <algorithm>
#include <cmath>

namespace plane {

inline double dot(QPointF a, QPointF b)
{
    return a.x() * b.x() + a.y() * b.y();
}

inline double length(QPointF v) { return std::hypot(v.x(), v.y()); }

inline double distance(QPointF a, QPointF b) { return length(a - b); }

/// The direction of v; (1, 0) for a null vector.
inline QPointF unit(QPointF v)
{
    double n = length(v);
    return n < 1e-12 ? QPointF(1, 0) : v / n;
}

/// The foot of the perpendicular from p to the line through a and b.
inline QPointF foot(QPointF p, QPointF a, QPointF b)
{
    QPointF d = b - a;
    double dd = dot(d, d);
    return dd < 1e-24 ? a : a + d * (dot(p - a, d) / dd);
}

inline double distanceToSegment(QPointF p, QPointF a, QPointF b)
{
    QPointF d = b - a;
    double dd = dot(d, d);
    double t = dd < 1e-24 ? 0 : std::clamp(dot(p - a, d) / dd, 0.0, 1.0);
    return distance(a + d * t, p);
}

/// A number as few digits as it needs, up to some decimals: "12",
/// "1.5", never "-0".
inline QString numberText(double v, int decimals = 3)
{
    QString t = QString::number(v, 'f', decimals);
    while (t.contains('.') && (t.endsWith('0') || t.endsWith('.')))
        t.chop(1);
    return t == "-0" ? "0" : t;
}

} // namespace plane
