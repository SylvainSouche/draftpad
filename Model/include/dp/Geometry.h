/// @file Geometry.h
/// Plain 2D geometry values used by feature types and constraints.
#pragma once

#include <cmath>
#include <numbers>

namespace dp {

/// A 2D vector or position, in drawing units.
struct Vec2 {
    double x = 0; ///< Abscissa.
    double y = 0; ///< Ordinate.

    /// Sum of two vectors.
    Vec2 operator+(Vec2 o) const { return {x + o.x, y + o.y}; }
    /// Difference of two vectors.
    Vec2 operator-(Vec2 o) const { return {x - o.x, y - o.y}; }
    /// Vector scaled by a factor.
    Vec2 operator*(double k) const { return {x * k, y * k}; }
    /// Dot product.
    double dot(Vec2 o) const { return x * o.x + y * o.y; }
    /// Z component of the cross product.
    double cross(Vec2 o) const { return x * o.y - y * o.x; }
    /// Euclidean length.
    double norm() const { return std::hypot(x, y); }
};

/// A line, either a segment from p to q or the infinite line through
/// them.
struct Line {
    Vec2 p;                ///< First point.
    Vec2 q;                ///< Second point.
    bool infinite = false; ///< True for an infinite line.
};

/// A circle, or an arc of it running counterclockwise from start to
/// end. Angles are in degrees.
struct Circle {
    Vec2 center;          ///< Center.
    double radius = 0;    ///< Radius, in drawing units.
    bool arc = false;     ///< True when only start..end is drawn.
    double start = 0;     ///< Start angle of an arc, in degrees.
    double end = 360;     ///< End angle of an arc, in degrees.
};

/// An affine map of the plane: p -> (a x + b y + tx, c x + d y + ty).
struct Affine {
    double a = 1, b = 0, c = 0, d = 1; ///< Linear part, by rows.
    double tx = 0, ty = 0;             ///< Translation.

    /// The image of a point.
    Vec2 apply(Vec2 p) const
    {
        return {a * p.x + b * p.y + tx, c * p.x + d * p.y + ty};
    }
    /// The image of a direction: the linear part only.
    Vec2 linear(Vec2 v) const
    {
        return {a * v.x + b * v.y, c * v.x + d * v.y};
    }
    /// True when the map reverses orientation, as a mirror does.
    bool mirrors() const { return a * d - b * c < 0; }

    /// A translation.
    static Affine translation(Vec2 t) { return {1, 0, 0, 1, t.x, t.y}; }
    /// The point symmetry about a center.
    static Affine central(Vec2 c) { return {-1, 0, 0, -1, 2 * c.x, 2 * c.y}; }
    /// The mirror about the line through p with direction u.
    static Affine mirror(Vec2 p, Vec2 u)
    {
        double n = u.dot(u);
        double a = (u.x * u.x - u.y * u.y) / n, b = 2 * u.x * u.y / n;
        Affine m{a, b, b, -a, 0, 0};
        Vec2 q = m.linear(p);
        m.tx = p.x - q.x;
        m.ty = p.y - q.y;
        return m;
    }
};

/// Converts degrees to radians.
inline double toRadians(double deg) { return deg * std::numbers::pi / 180; }

/// Converts radians to degrees.
inline double toDegrees(double rad) { return rad * 180 / std::numbers::pi; }

/// The point of a circle at an angle given in degrees.
inline Vec2 pointAt(const Circle &c, double deg)
{
    double a = toRadians(deg);
    return {c.center.x + c.radius * std::cos(a),
            c.center.y + c.radius * std::sin(a)};
}

} // namespace dp
