// Constraint and dimension types of the basic plugin.
//
// A dimension (angle, distance, dx, dy, length, fixed) is a constraint
// when its "constraint" property is true, the default, and an
// annotation otherwise: the same leader then only shows the value.
#include "Basic.h"

#include <cmath>
#include <algorithm>
#include <optional>

namespace dp::basic {

namespace {

bool isCurve(Shape s) { return s == Shape::Line || s == Shape::Circle; }

/// The params holding the center of a circle or arc: its own, those of
/// its center point, or those of the circle an arc lies on.
std::vector<std::pair<Id, std::size_t>> centerParams(Id id,
                                                     const Evaluator &ev)
{
    const Feature &c = ev.feature(id);
    std::vector<Ref> in = inputs(c);
    if (in.empty() || in.size() == 2)
        return {{id, 0}, {id, 1}};
    if (in.size() == 1 && in[0].id != 0 && in[0].vertex.empty() &&
        ev.feature(in[0].id).type == "point")
        return {{in[0].id, 0}, {in[0].id, 1}};
    if (in.size() == 3 && in[0].id != 0 && in[0].vertex.empty())
        return centerParams(in[0].id, ev);
    return {};
}

/// The distance from a point to a curve, zero when it lies on it.
double offCurve(Vec2 p, const Ref &curve, const Evaluator &ev)
{
    if (ev.shape(curve) == Shape::Line)
        return signedDistance(p, ev.line(curve));
    Circle c = ev.circle(curve);
    return (p - c.center).norm() - c.radius;
}

/// A constraint that always constrains and has no value.
class Simple : public FeatureType {
public:
    std::vector<PropSpec> props() const override
    {
        return {{"leader", PropKind::Place, "Where its label is"}};
    }
    Role role(const Feature &) const override
    {
        return Role::Constraint;
    }
    std::vector<ParamSpec> params(const Feature &) const override
    {
        return {};
    }
};

// @impl 0f87-6b19-659b-6bf6
class Coincident : public Simple {
public:
    std::string name() const override { return "coincident"; }
    std::string description() const override
    {
        return "Two points at the same place, or a point on a line or "
               "circle; concentric is coincident(center(c1), "
               "center(c2))";
    }
    void validate(const Feature &f, const Evaluator &ev) const override
    {
        expectRefs(f, 2, 2);
        Shape a = ev.shape(f.refs[0]), b = ev.shape(f.refs[1]);
        bool ok = (a == Shape::Point && (b == Shape::Point || isCurve(b)))
                  || (b == Shape::Point && isCurve(a));
        if (!ok)
            badFeature(f, "joins two points or a point and a curve");
    }
    int equationCount(const Feature &f,
                      const Evaluator &ev) const override
    {
        return ev.shape(f.refs[0]) == Shape::Point &&
                       ev.shape(f.refs[1]) == Shape::Point
                   ? 2
                   : 1;
    }
    void residuals(const Feature &f, const Evaluator &ev,
                   double *out) const override
    {
        const Ref &a = f.refs[0], &b = f.refs[1];
        if (ev.shape(a) == Shape::Point && ev.shape(b) == Shape::Point) {
            Vec2 d = ev.point(b) - ev.point(a);
            out[0] = d.x;
            out[1] = d.y;
        } else if (ev.shape(a) == Shape::Point) {
            out[0] = offCurve(ev.point(a), b, ev);
        } else {
            out[0] = offCurve(ev.point(b), a, ev);
        }
    }
};

/// Horizontal or vertical: of a line, or between two points.
class Axial : public Simple {
public:
    explicit Axial(bool horizontal) : horizontal_(horizontal) {}
    std::string name() const override
    {
        return horizontal_ ? "horizontal" : "vertical";
    }
    std::string description() const override
    {
        return std::string("Makes a line, or two points, ") +
               (horizontal_ ? "horizontal" : "vertical");
    }
    void validate(const Feature &f, const Evaluator &ev) const override
    {
        expectRefs(f, 1, 2);
        Shape want = f.refs.size() == 1 ? Shape::Line : Shape::Point;
        for (const Ref &r : f.refs)
            if (ev.shape(r) != want)
                badFeature(f, "takes one line or two points");
    }
    int equationCount(const Feature &, const Evaluator &) const override
    {
        return 1;
    }
    void residuals(const Feature &f, const Evaluator &ev,
                   double *out) const override
    {
        Vec2 a, b;
        if (f.refs.size() == 1) {
            Line l = ev.line(f.refs[0]);
            a = l.p;
            b = l.q;
        } else {
            a = ev.point(f.refs[0]);
            b = ev.point(f.refs[1]);
        }
        out[0] = horizontal_ ? b.y - a.y : b.x - a.x;
    }

private:
    bool horizontal_;
};

/// Parallel or orthogonal lines.
class Relative : public Simple {
public:
    explicit Relative(bool parallel) : parallel_(parallel) {}
    std::string name() const override
    {
        return parallel_ ? "parallel" : "orthogonal";
    }
    std::string description() const override
    {
        return std::string("Makes two lines ") +
               (parallel_ ? "parallel" : "orthogonal");
    }
    void validate(const Feature &f, const Evaluator &ev) const override
    {
        expectRefs(f, 2, 2);
        for (const Ref &r : f.refs)
            if (ev.shape(r) != Shape::Line)
                badFeature(f, "takes two lines");
    }
    int equationCount(const Feature &, const Evaluator &) const override
    {
        return 1;
    }
    void residuals(const Feature &f, const Evaluator &ev,
                   double *out) const override
    {
        Vec2 a = direction(ev.line(f.refs[0]));
        Vec2 b = direction(ev.line(f.refs[1]));
        out[0] = parallel_ ? a.cross(b) : a.dot(b);
    }

private:
    bool parallel_;
};

/// The end point two features share, when they share one: a polyline's
/// segment and the arc after it.
std::optional<Ref> sharedEnd(const Ref &a, const Ref &b,
                             const Evaluator &ev)
{
    if (a.id == 0 || b.id == 0 || !a.vertex.empty() || !b.vertex.empty())
        return std::nullopt;
    auto ends = [&](const Ref &r) {
        std::vector<Ref> v;
        const Feature &f = ev.feature(r.id);
        for (const char *which : {"start", "end"})
            if (auto p = ev.typeOf(f).vertexPoint(f, which))
                v.push_back(*p);
        return v;
    };
    std::vector<Ref> ea = ends(a), eb = ends(b);
    for (const Ref &p : ea)
        if (std::find(eb.begin(), eb.end(), p) != eb.end())
            return p;
    return std::nullopt;
}

class Tangent : public Simple {
public:
    std::string name() const override { return "tangent"; }
    std::vector<PropSpec> props() const override
    {
        return {{"side", PropKind::Number,
                 "Which side of the line the circle is on, 1 or -1; of "
                 "two circles, 0 outside, 1 or -1 one in the other"},
                {"leader", PropKind::Place, "Where its label is"}};
    }
    std::string description() const override
    {
        return "Makes a line and a circle, or two circles, tangent";
    }
    void validate(const Feature &f, const Evaluator &ev) const override
    {
        expectRefs(f, 2, 2);
        Shape a = ev.shape(f.refs[0]), b = ev.shape(f.refs[1]);
        if (!(a == Shape::Circle && isCurve(b)) &&
            !(b == Shape::Circle && a == Shape::Line))
            badFeature(f, "takes a line and a circle, or two circles");
    }
    /// Keeps the side the geometry is on when the constraint is made.
    void complete(Feature &f, const Evaluator &ev) const override
    {
        if (f.props.contains("side") || f.refs.size() != 2)
            return;
        Shape a = ev.shape(f.refs[0]), b = ev.shape(f.refs[1]);
        if (a == Shape::Circle && b == Shape::Circle) {
            Circle c1 = ev.circle(f.refs[0]), c2 = ev.circle(f.refs[1]);
            double d = (c2.center - c1.center).norm();
            bool inside = d < std::max(c1.radius, c2.radius);
            f.props["side"] = inside ? (c1.radius >= c2.radius ? 1 : -1)
                                     : 0;
        } else {
            const Ref &l = a == Shape::Line ? f.refs[0] : f.refs[1];
            const Ref &c = a == Shape::Line ? f.refs[1] : f.refs[0];
            double s = signedDistance(ev.circle(c).center, ev.line(l));
            f.props["side"] = s >= 0 ? 1 : -1;
        }
    }
    int equationCount(const Feature &, const Evaluator &) const override
    {
        return 1;
    }
    void residuals(const Feature &f, const Evaluator &ev,
                   double *out) const override
    {
        int side = f.props.value("side", 1);
        Shape a = ev.shape(f.refs[0]), b = ev.shape(f.refs[1]);
        // @impl 0f87-6b19-79bd-b2b8
        // Meeting at a shared point, they are tangent there: the radius
        // to it is normal to the line, or along the other radius. (The
        // distance form is degenerate there: its gradient vanishes.)
        if (auto p = sharedEnd(f.refs[0], f.refs[1], ev)) {
            Vec2 at = ev.point(*p);
            if (a == Shape::Circle && b == Shape::Circle) {
                Vec2 u = ev.circle(f.refs[0]).center - at;
                Vec2 v = ev.circle(f.refs[1]).center - at;
                out[0] = u.cross(v) / std::max(u.norm(), 1e-12);
            } else {
                const Ref &l = a == Shape::Line ? f.refs[0] : f.refs[1];
                const Ref &c = a == Shape::Line ? f.refs[1] : f.refs[0];
                Line line = ev.line(l);
                Vec2 d = line.q - line.p;
                out[0] = (ev.circle(c).center - at).dot(d) /
                         std::max(d.norm(), 1e-12);
            }
            return;
        }
        if (a == Shape::Circle && b == Shape::Circle) {
            Circle c1 = ev.circle(f.refs[0]), c2 = ev.circle(f.refs[1]);
            double d = (c2.center - c1.center).norm();
            double target = side == 0 ? c1.radius + c2.radius
                                      : side * (c1.radius - c2.radius);
            out[0] = d - target;
            return;
        }
        const Ref &l = a == Shape::Line ? f.refs[0] : f.refs[1];
        const Ref &c = a == Shape::Line ? f.refs[1] : f.refs[0];
        Circle circle = ev.circle(c);
        out[0] = side * signedDistance(circle.center, ev.line(l)) -
                 circle.radius;
    }
};

// @impl 0f87-6b20-1a37-2adf
/// Two lines on one line: both ends of the second on the first. When
/// they share an end point that one is on it already, and its distance
/// has no gradient: the far end alone is the equation.
class Collinear : public Simple {
public:
    std::string name() const override { return "collinear"; }
    std::string description() const override
    {
        return "Puts two lines on one line";
    }
    void validate(const Feature &f, const Evaluator &ev) const override
    {
        expectRefs(f, 2, 2);
        for (const Ref &r : f.refs)
            if (ev.shape(r) != Shape::Line)
                badFeature(f, "takes two lines");
    }
    int equationCount(const Feature &f, const Evaluator &ev) const override
    {
        return sharedEnd(f.refs[0], f.refs[1], ev) ? 1 : 2;
    }
    void residuals(const Feature &f, const Evaluator &ev,
                   double *out) const override
    {
        Line a = ev.line(f.refs[0]), b = ev.line(f.refs[1]);
        if (auto p = sharedEnd(f.refs[0], f.refs[1], ev)) {
            Vec2 at = ev.point(*p);
            Vec2 far = (b.p - at).norm() > (b.q - at).norm() ? b.p : b.q;
            out[0] = signedDistance(far, a);
            return;
        }
        out[0] = signedDistance(b.p, a);
        out[1] = signedDistance(b.q, a);
    }
};

// @impl 0f87-6b19-659b-6bf6
class Symmetric : public Simple {
public:
    std::string name() const override { return "symmetric"; }
    std::string description() const override
    {
        return "Makes two points symmetric about a line (axial) or a "
               "point (central)";
    }
    void validate(const Feature &f, const Evaluator &ev) const override
    {
        expectRefs(f, 3, 3);
        Shape axis = ev.shape(f.refs[2]);
        if (ev.shape(f.refs[0]) != Shape::Point ||
            ev.shape(f.refs[1]) != Shape::Point ||
            (axis != Shape::Point && axis != Shape::Line))
            badFeature(f, "takes two points and a line or a point");
    }
    int equationCount(const Feature &, const Evaluator &) const override
    {
        return 2;
    }
    void residuals(const Feature &f, const Evaluator &ev,
                   double *out) const override
    {
        Vec2 a = ev.point(f.refs[0]), b = ev.point(f.refs[1]);
        if (ev.shape(f.refs[2]) == Shape::Point) {
            Vec2 c = ev.point(f.refs[2]);
            out[0] = a.x + b.x - 2 * c.x;
            out[1] = a.y + b.y - 2 * c.y;
            return;
        }
        Line axis = ev.line(f.refs[2]);
        out[0] = signedDistance((a + b) * 0.5, axis);
        out[1] = (b - a).dot(direction(axis));
    }
};

// @impl 0f87-6b19-659b-6bf6
class CurveParameter : public Simple {
public:
    std::string name() const override { return "curveParameter"; }
    std::vector<PropSpec> props() const override
    {
        return {{"value", PropKind::Number,
                 "Where on the curve: 0 to 1, or degrees on a circle"},
                {"leader", PropKind::Place, "Where its label is"}};
    }
    std::string description() const override
    {
        return "Puts a point at parameter props.value of a line or arc "
               "(0 start, 0.5 middle, 1 end), or at an angle in degrees "
               "on a circle";
    }
    ValueKind valueKind(const Feature &) const override
    {
        return ValueKind::Scalar;
    }
    void validate(const Feature &f, const Evaluator &ev) const override
    {
        expectRefs(f, 2, 2);
        if (ev.shape(f.refs[0]) != Shape::Point ||
            !isCurve(ev.shape(f.refs[1])))
            badFeature(f, "takes a point and a curve");
        if (!f.props.contains("value"))
            badFeature(f, "needs props.value");
    }
    void complete(Feature &f, const Evaluator &ev) const override
    {
        if (f.refs.size() != 2 || f.props.contains("value"))
            return;
        Vec2 p = ev.point(f.refs[0]);
        if (ev.shape(f.refs[1]) == Shape::Line) {
            Line l = ev.line(f.refs[1]);
            Vec2 d = l.q - l.p;
            f.props["value"] = (p - l.p).dot(d) / d.dot(d);
            return;
        }
        Circle c = ev.circle(f.refs[1]);
        Vec2 v = p - c.center;
        double deg = toDegrees(std::atan2(v.y, v.x));
        f.props["value"] = c.arc ? (deg - c.start) / (c.end - c.start)
                                 : deg;
    }
    int equationCount(const Feature &, const Evaluator &) const override
    {
        return 2;
    }
    void residuals(const Feature &f, const Evaluator &ev,
                   double *out) const override
    {
        double t = f.props.value("value", 0.0);
        Vec2 at;
        if (ev.shape(f.refs[1]) == Shape::Line) {
            Line l = ev.line(f.refs[1]);
            at = l.p + (l.q - l.p) * t;
        } else {
            Circle c = ev.circle(f.refs[1]);
            at = pointAt(c, c.arc ? c.start + t * (c.end - c.start) : t);
        }
        Vec2 d = ev.point(f.refs[0]) - at;
        out[0] = d.x;
        out[1] = d.y;
    }
};

/// The properties of every dimension, and those given.
std::vector<PropSpec> dimensionProps(std::vector<PropSpec> own)
{
    own.push_back({"constraint", PropKind::Flag,
                   "Whether it constrains, the default, or only shows what "
                   "it measures"});
    own.push_back({"leader", PropKind::Place, "Where its label is"});
    return own;
}

/// A dimension: a measured value with a leader, constraining when its
/// "constraint" property is true.
// @impl 0f87-6b19-659b-6bf6
// @impl 0f87-6b19-9bad-e2a3
class Dimension : public FeatureType {
public:
    std::vector<PropSpec> props() const override
    {
        return dimensionProps(
            {{"value", PropKind::Number, "What it asks for"}});
    }
    Role role(const Feature &f) const override
    {
        return f.props.value("constraint", true) ? Role::Constraint
                                                 : Role::Annotation;
    }
    std::vector<ParamSpec> params(const Feature &) const override
    {
        return {};
    }
    void complete(Feature &f, const Evaluator &ev) const override
    {
        if (!f.props.contains("constraint"))
            f.props["constraint"] = true;
        // @impl 0f87-6b39-07d2-9f31
        // It measures its inputs: refused here when they are not its own.
        validate(f, ev);
        if (!f.props.contains("value"))
            if (auto m = measure(f, ev))
                f.props["value"] = *m;
    }
    int equationCount(const Feature &f,
                      const Evaluator &) const override
    {
        return role(f) == Role::Constraint ? 1 : 0;
    }
    void residuals(const Feature &f, const Evaluator &ev,
                   double *out) const override
    {
        out[0] = *measure(f, ev) - f.props.value("value", 0.0);
    }
};

// @impl 0f87-6b19-659b-6bf6
class Angle : public Dimension {
public:
    std::string name() const override { return "angle"; }
    std::string description() const override
    {
        return "The angle in degrees from a first line to a second; a "
               "line can be an axis, {\"frame\": \"x-axis\"}";
    }
    ValueKind valueKind(const Feature &) const override
    {
        return ValueKind::Angle;
    }
    void validate(const Feature &f, const Evaluator &ev) const override
    {
        expectRefs(f, 2, 2);
        for (const Ref &r : f.refs)
            if (ev.shape(r) != Shape::Line)
                badFeature(f, "takes two lines");
    }
    std::optional<double> measure(const Feature &f,
                                  const Evaluator &ev) const override
    {
        Vec2 a = direction(ev.line(f.refs[0]));
        Vec2 b = direction(ev.line(f.refs[1]));
        return toDegrees(std::atan2(a.cross(b), a.dot(b)));
    }
    void residuals(const Feature &f, const Evaluator &ev,
                   double *out) const override
    {
        double target = toRadians(f.props.value("value", 0.0));
        out[0] = wrapAngle(toRadians(*measure(f, ev)) - target);
    }
};

// @impl 0f87-6b19-659b-6bf6
class Distance : public Dimension {
public:
    std::string name() const override { return "distance"; }
    std::vector<PropSpec> props() const override
    {
        return dimensionProps(
            {{"value", PropKind::Number, "What it asks for"},
             {"crossing", PropKind::Flag,
              "Whether its lines crossed as it was made, which zero "
              "leaves as they are"}});
    }
    std::string description() const override
    {
        return "The distance between two points, a point and a line, or "
               "two lines: parallel, which the constraint keeps them, or "
               "0 when they cross";
    }
    void validate(const Feature &f, const Evaluator &ev) const override
    {
        expectRefs(f, 2, 2);
        for (const Ref &r : f.refs) {
            Shape s = ev.shape(r);
            if (s != Shape::Point && s != Shape::Line)
                badFeature(f, "takes points and lines");
        }
    }
    std::optional<double> measure(const Feature &f,
                                  const Evaluator &ev) const override
    {
        const Ref &a = f.refs[0], &b = f.refs[1];
        bool pa = ev.shape(a) == Shape::Point;
        bool pb = ev.shape(b) == Shape::Point;
        if (pa && pb)
            return (ev.point(b) - ev.point(a)).norm();
        if (pa || pb)
            return std::abs(gap(f, ev));
        // @impl 0f87-6b21-165f-64bc
        if (!parallel(f, ev))
            return 0; // extended, they cross
        return std::abs(gap(f, ev));
    }
    // @impl 0f87-6b21-165f-64bc
    /// Notes that the lines crossed: their distance is zero as they
    /// are, not a reason to put them on one line.
    void complete(Feature &f, const Evaluator &ev) const override
    {
        Dimension::complete(f, ev);
        f.props.erase("crossing");
        if (lines(f, ev) && !parallel(f, ev) &&
            f.props.value("value", 0.0) == 0)
            f.props["crossing"] = true;
    }
    int equationCount(const Feature &f, const Evaluator &ev) const override
    {
        if (role(f) != Role::Constraint)
            return 0;
        if (!lines(f, ev))
            return 1;
        bool crossing = f.props.value("crossing", false) &&
                        f.props.value("value", 0.0) == 0 &&
                        !parallel(f, ev);
        return crossing ? 0 : 2;
    }
    int impliedEquations(const Feature &f,
                         const Evaluator &ev) const override
    {
        return lines(f, ev) ? 1 : 0; // parallel
    }
    void residuals(const Feature &f, const Evaluator &ev,
                   double *out) const override
    {
        const bool points = ev.shape(f.refs[0]) == Shape::Point &&
                            ev.shape(f.refs[1]) == Shape::Point;
        if (points) {
            Dimension::residuals(f, ev, out);
            return;
        }
        // Signed, on the side it is: the gradient of an absolute value
        // vanishes at zero, where it could then neither stay nor leave.
        double value = f.props.value("value", 0.0), d = gap(f, ev);
        if (value < 0)
            out[0] = std::abs(d) - value; // no such distance
        else if (value > 0 && d < -1e-3 * value)
            out[0] = -d - value;
        else
            out[0] = d - value;
        if (!lines(f, ev))
            return;
        // Parallel: both ends of the second as far from the first. As a
        // length, not an angle, which an end sent to infinity makes as
        // small as wanted.
        Line b = ev.line(f.refs[1]);
        out[1] = direction(ev.line(f.refs[0])).cross(b.q - b.p);
    }

private:
    static bool lines(const Feature &f, const Evaluator &ev)
    {
        return ev.shape(f.refs[0]) == Shape::Line &&
               ev.shape(f.refs[1]) == Shape::Line;
    }
    /// Parallel to a millionth, well over what the solver leaves.
    static bool parallel(const Feature &f, const Evaluator &ev)
    {
        return std::abs(direction(ev.line(f.refs[0]))
                            .cross(direction(ev.line(f.refs[1])))) < 1e-6;
    }
    /// From a line to a point, or to the middle of a second line:
    /// signed.
    static double gap(const Feature &f, const Evaluator &ev)
    {
        if (ev.shape(f.refs[0]) == Shape::Point)
            return signedDistance(ev.point(f.refs[0]), ev.line(f.refs[1]));
        if (ev.shape(f.refs[1]) == Shape::Point)
            return signedDistance(ev.point(f.refs[1]), ev.line(f.refs[0]));
        Line b = ev.line(f.refs[1]);
        return signedDistance((b.p + b.q) * 0.5, ev.line(f.refs[0]));
    }
};

// @impl 0f87-6b19-659b-6bf6
class AxisDistance : public Dimension {
public:
    explicit AxisDistance(bool x) : x_(x) {}
    std::string name() const override { return x_ ? "dx" : "dy"; }
    std::string description() const override
    {
        return std::string("The signed ") + (x_ ? "horizontal" : "vertical")
               + " distance from a first point to a second";
    }
    void validate(const Feature &f, const Evaluator &ev) const override
    {
        expectRefs(f, 2, 2);
        for (const Ref &r : f.refs)
            if (ev.shape(r) != Shape::Point)
                badFeature(f, "takes two points");
    }
    std::optional<double> measure(const Feature &f,
                                  const Evaluator &ev) const override
    {
        Vec2 d = ev.point(f.refs[1]) - ev.point(f.refs[0]);
        return x_ ? d.x : d.y;
    }

private:
    bool x_;
};

// @impl 0f87-6b19-659b-6bf6
class Length : public Dimension {
public:
    std::string name() const override { return "length"; }
    std::vector<PropSpec> props() const override
    {
        return dimensionProps(
            {{"value", PropKind::Number, "What it asks for"},
             {"measure", PropKind::Text, "Of a circle, the radius unless "
              "said", {"radius", "diameter"}}});
    }
    std::string description() const override
    {
        return "The length of a segment, or the radius of a circle or "
               "arc (props.measure \"diameter\" for its diameter)";
    }
    void validate(const Feature &f, const Evaluator &ev) const override
    {
        expectRefs(f, 1, 1);
        Shape s = ev.shape(f.refs[0]);
        if (s != Shape::Line && s != Shape::Circle)
            badFeature(f, "takes a segment or a circle");
        if (s == Shape::Line && ev.line(f.refs[0]).infinite)
            badFeature(f, "has no length on an infinite line");
    }
    std::optional<double> measure(const Feature &f,
                                  const Evaluator &ev) const override
    {
        if (ev.shape(f.refs[0]) == Shape::Line) {
            Line l = ev.line(f.refs[0]);
            return (l.q - l.p).norm();
        }
        double r = ev.circle(f.refs[0]).radius;
        return f.props.value("measure", "radius") == "diameter" ? 2 * r
                                                                : r;
    }
    // @impl 0f87-6b19-73be-51f7
    /// A radius or diameter keeps the circle's center where it is.
    std::vector<std::pair<Id, std::size_t>>
    kept(const Feature &f, const Evaluator &ev) const override
    {
        if (f.refs.size() != 1 || f.refs[0].id == 0 ||
            ev.shape(f.refs[0]) != Shape::Circle)
            return {};
        return centerParams(f.refs[0].id, ev);
    }
};

/// Fixes a point at x-y, or only its x or y (props.axes); as an
/// annotation it is the x-y annotation.
// @impl 0f87-6b19-659b-6bf6
// @impl 0f87-6b19-7ad3-4d88
/// Fixes a point where it is; on a line, circle or arc, fixes its
/// position and orientation but not its dimensions: the start and the
/// direction of a line, the center of a circle, the center and start
/// of an arc.
class Fixed : public Dimension {
public:
    std::string name() const override { return "fixed"; }
    std::vector<PropSpec> props() const override
    {
        return dimensionProps(
            {{"axes", PropKind::Text, "What of a point is fixed",
              {"xy", "x", "y"}},
             {"x", PropKind::Number, "Where it is fixed"},
             {"y", PropKind::Number, "Where it is fixed"},
             {"angle", PropKind::Number,
              "The direction of a line, the start of an arc"}});
    }
    std::string description() const override
    {
        return "Fixes a point at props.x, props.y (props.axes xy, x or "
               "y), or the position and orientation of a line, circle "
               "or arc (props.x, props.y, props.angle): a line's start "
               "and direction, a circle's center, an arc's center and "
               "start; as an annotation, shows its coordinates";
    }
    std::vector<std::pair<std::string, ValueKind>>
    valueProps(const Feature &) const override
    {
        return {{"x", ValueKind::Length},
                {"y", ValueKind::Length},
                {"angle", ValueKind::Angle}};
    }
    void validate(const Feature &f, const Evaluator &ev) const override
    {
        expectRefs(f, 1, 1);
        Shape s = ev.shape(f.refs[0]);
        if (s != Shape::Point && s != Shape::Line && s != Shape::Circle)
            badFeature(f, "takes a point, a line, a circle or an arc");
        if (s == Shape::Line && ev.line(f.refs[0]).infinite)
            badFeature(f, "takes a segment, not an infinite line");
        std::string axes = f.props.value("axes", "xy");
        if (axes != "xy" && axes != "x" && axes != "y")
            badFeature(f, "has props.axes xy, x or y");
        if (axes != "xy" && s != Shape::Point)
            badFeature(f, "fixes one axis of a point only");
    }
    void complete(Feature &f, const Evaluator &ev) const override
    {
        if (!f.props.contains("constraint"))
            f.props["constraint"] = true;
        if (f.refs.size() != 1)
            return;
        Vec2 p;
        std::optional<double> angle;
        switch (ev.shape(f.refs[0])) {
        case Shape::Line: {
            Line l = ev.line(f.refs[0]);
            p = l.p;
            angle = toDegrees(std::atan2(l.q.y - l.p.y, l.q.x - l.p.x));
            break;
        }
        case Shape::Circle: {
            Circle c = ev.circle(f.refs[0]);
            p = c.center;
            if (c.arc)
                angle = c.start;
            break;
        }
        default:
            p = ev.point(f.refs[0]);
        }
        if (!f.props.contains("x"))
            f.props["x"] = p.x;
        if (!f.props.contains("y"))
            f.props["y"] = p.y;
        if (angle && !f.props.contains("angle"))
            f.props["angle"] = *angle;
    }
    int equationCount(const Feature &f,
                      const Evaluator &ev) const override
    {
        if (role(f) != Role::Constraint)
            return 0;
        Shape s = ev.shape(f.refs[0]);
        if (s == Shape::Line)
            return 3;
        if (s == Shape::Circle)
            return ev.circle(f.refs[0]).arc ? 3 : 2;
        return f.props.value("axes", "xy") == "xy" ? 2 : 1;
    }
    void residuals(const Feature &f, const Evaluator &ev,
                   double *out) const override
    {
        Vec2 at{f.props.value("x", 0.0), f.props.value("y", 0.0)};
        double angle = toRadians(f.props.value("angle", 0.0));
        Shape s = ev.shape(f.refs[0]);
        if (s == Shape::Line) {
            // The turn, as a length: how far the end moves.
            Line l = ev.line(f.refs[0]);
            Vec2 d = l.q - l.p;
            out[0] = l.p.x - at.x;
            out[1] = l.p.y - at.y;
            out[2] = wrapAngle(std::atan2(d.y, d.x) - angle) *
                     std::max(d.norm(), 1e-9);
            return;
        }
        if (s == Shape::Circle) {
            Circle c = ev.circle(f.refs[0]);
            out[0] = c.center.x - at.x;
            out[1] = c.center.y - at.y;
            if (c.arc)
                out[2] = wrapAngle(toRadians(c.start) - angle) *
                         std::max(c.radius, 1e-9);
            return;
        }
        Vec2 p = ev.point(f.refs[0]);
        std::string axes = f.props.value("axes", "xy");
        if (axes == "xy") {
            out[0] = p.x - at.x;
            out[1] = p.y - at.y;
        } else {
            out[0] = axes == "x" ? p.x - at.x : p.y - at.y;
        }
    }
};

} // namespace

void registerConstraints(Registry &registry)
{
    registry.addFeatureType(std::make_unique<Coincident>());
    // @impl 0f87-6b19-659b-6bf6
    registry.addFeatureType(std::make_unique<Axial>(true));
    // @impl 0f87-6b19-659b-6bf6
    registry.addFeatureType(std::make_unique<Axial>(false));
    // @impl 0f87-6b19-659b-6bf6
    registry.addFeatureType(std::make_unique<Relative>(true));
    // @impl 0f87-6b19-659b-6bf6
    registry.addFeatureType(std::make_unique<Relative>(false));
    registry.addFeatureType(std::make_unique<Tangent>());
    // @impl 0f87-6b20-1a37-2adf
    registry.addFeatureType(std::make_unique<Collinear>());
    registry.addFeatureType(std::make_unique<Symmetric>());
    registry.addFeatureType(std::make_unique<CurveParameter>());
    registry.addFeatureType(std::make_unique<Angle>());
    registry.addFeatureType(std::make_unique<Distance>());
    registry.addFeatureType(std::make_unique<AxisDistance>(true));
    registry.addFeatureType(std::make_unique<AxisDistance>(false));
    registry.addFeatureType(std::make_unique<Length>());
    registry.addFeatureType(std::make_unique<Fixed>());
}

} // namespace dp::basic
