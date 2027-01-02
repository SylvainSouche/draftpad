// Geometry types of the basic plugin.
//
// A feature produced by an operation, such as a part of a cut, has that
// operation as its first input and props.operation set; its geometric
// inputs follow.
#include "Basic.h"

#include <cmath>

namespace dp::basic {

namespace {

void expectPoint(const Feature &f, const Evaluator &ev, const Ref &r)
{
    if (ev.shape(r) != Shape::Point)
        badFeature(f, "needs a point as input");
}

/// Checks the operation input of a produced feature, and the number of
/// its geometric inputs.
void expectInputs(const Feature &f, const Evaluator &ev, std::size_t min,
                  std::size_t max)
{
    std::size_t k = firstInput(f);
    if (k == 1 && (f.refs.empty() || f.refs[0].id == 0 ||
                   ev.feature(f.refs[0].id).type != "cut"))
        badFeature(f, "produced by an operation has it as first input");
    std::size_t n = f.refs.size() - std::min(k, f.refs.size());
    if (n < min || n > max)
        badFeature(f, "takes " + std::to_string(min) +
                          (min == max ? "" : " to " + std::to_string(max)) +
                          " geometric inputs");
}

/// An angle in degrees brought into [0, 360).
double normalDegrees(double deg)
{
    deg = std::fmod(deg, 360.0);
    return deg < 0 ? deg + 360 : deg;
}

// @impl 0f87-6b38-fd89-de4d
/// The end of an arc from a start, both in degrees: an arc turns
/// counterclockwise, so that an end before its start is turns further on.
double endAfter(double start, double end)
{
    if (end >= start)
        return end;
    return end + 360 * (std::floor((start - end) / 360) + 1);
}

/// The direction angle of a vector, in degrees.
double angleOf(Vec2 v) { return toDegrees(std::atan2(v.y, v.x)); }

// @impl 0f87-6b19-659b-a7c4
class PointType : public FeatureType {
public:
    std::string name() const override { return "point"; }
    std::string description() const override
    {
        return "A point at x, y; with anchors, kept on those curves";
    }
    Role role(const Feature &) const override { return Role::Geometry; }
    std::vector<ParamSpec> params(const Feature &) const override
    {
        return {{"x", ValueKind::Length}, {"y", ValueKind::Length}};
    }
    void validate(const Feature &f, const Evaluator &) const override
    {
        expectRefs(f, 0, 0);
    }
    void transform(Feature &f, const Affine &m) const override
    {
        Vec2 p = m.apply({f.params[0], f.params[1]});
        f.params = {p.x, p.y};
    }
    Shape shape(const Feature &) const override { return Shape::Point; }
    Vec2 point(const Feature &f, const Evaluator &) const override
    {
        return {f.params[0], f.params[1]};
    }
};

// @impl 0f87-6b19-659b-a7c4
class LineType : public FeatureType {
public:
    std::string name() const override { return "line"; }
    std::vector<PropSpec> props() const override
    {
        return {{"infinite", PropKind::Flag,
                 "Whether it goes on beyond its points"},
                {"operation", PropKind::Flag,
                 "Whether a cut or split made it"}};
    }
    std::string description() const override
    {
        return "A segment between two points, or with props.infinite "
               "the infinite line through them";
    }
    Role role(const Feature &) const override { return Role::Geometry; }
    std::vector<ParamSpec> params(const Feature &) const override
    {
        return {};
    }
    void validate(const Feature &f, const Evaluator &ev) const override
    {
        expectInputs(f, ev, 2, 2);
        for (const Ref &r : inputs(f))
            expectPoint(f, ev, r);
    }
    void transform(Feature &, const Affine &) const override {}
    Shape shape(const Feature &) const override { return Shape::Line; }
    Line line(const Feature &f, const Evaluator &ev) const override
    {
        std::size_t k = firstInput(f);
        return {ev.point(f.refs[k]), ev.point(f.refs[k + 1]),
                f.props.value("infinite", false)};
    }
    std::vector<std::string> vertices(const Feature &f) const override
    {
        if (f.props.value("infinite", false))
            return {};
        return {"start", "end", "middle"};
    }
    Vec2 vertex(const Feature &f, const std::string &which,
                const Evaluator &ev) const override
    {
        Line l = line(f, ev);
        if (!l.infinite) {
            if (which == "start")
                return l.p;
            if (which == "end")
                return l.q;
            if (which == "middle")
                return (l.p + l.q) * 0.5;
        }
        return FeatureType::vertex(f, which, ev);
    }
    // @impl 0f87-6b19-79bc-8614
    std::optional<Ref> vertexPoint(const Feature &f,
                                   const std::string &which) const override
    {
        if (f.props.value("infinite", false))
            return std::nullopt;
        std::size_t k = firstInput(f);
        if (which == "start")
            return f.refs[k];
        if (which == "end")
            return f.refs[k + 1];
        return std::nullopt;
    }
};

/// Circles and arcs share one circular geometry.
///
/// A circle has its own center (cx, cy) or a center point as input,
/// and a radius r. An arc has the same two forms plus start and end
/// angles; or its start and end points as inputs and its center
/// (cx, cy), kept as far from both; or a circle as input for its center
/// and radius, and its start and end points, anchored on that circle.
class CircularType : public FeatureType {
public:
    explicit CircularType(bool arc) : arc_(arc) {}

    std::string name() const override { return arc_ ? "arc" : "circle"; }
    std::vector<PropSpec> props() const override
    {
        return {{"operation", PropKind::Flag,
                 "Whether a cut or split made it"}};
    }
    std::string description() const override
    {
        return arc_ ? "An arc counterclockwise from start to end: center "
                      "cx, cy (or a center point input), radius r, "
                      "start and end in degrees; or start and end point "
                      "inputs and center cx, cy; or a circle input and "
                      "start and end point inputs"
                    : "A circle of center cx, cy (or a center point "
                      "input) and radius r";
    }
    Role role(const Feature &) const override { return Role::Geometry; }

    /// The form of a feature: 0 own center, 1 center point, 2 end points
    /// and own center, 3 on a circle with end points.
    static std::size_t form(const Feature &f) { return inputs(f).size(); }

    std::vector<ParamSpec> params(const Feature &f) const override
    {
        std::size_t n = form(f);
        std::vector<ParamSpec> p;
        if (n == 3)
            return p;
        if (n == 0 || n == 2)
            p = {{"cx", ValueKind::Length}, {"cy", ValueKind::Length}};
        if (n == 2)
            return p;
        p.push_back({"r", ValueKind::Length});
        if (arc_) {
            p.push_back({"start", ValueKind::Angle});
            p.push_back({"end", ValueKind::Angle});
        }
        return p;
    }
    void validate(const Feature &f, const Evaluator &ev) const override
    {
        expectInputs(f, ev, 0, arc_ ? 3 : 1);
        std::vector<Ref> in = inputs(f);
        if (in.size() == 1)
            expectPoint(f, ev, in[0]);
        if (in.size() == 2) {
            expectPoint(f, ev, in[0]);
            expectPoint(f, ev, in[1]);
            if (in[0] == in[1])
                badFeature(f, "needs two different end points");
        }
        if (in.size() == 3) {
            if (ev.shape(in[0]) != Shape::Circle)
                badFeature(f, "on a circle takes it as first input");
            expectPoint(f, ev, in[1]);
            expectPoint(f, ev, in[2]);
        }
        std::size_t r = in.empty() ? 2 : 0;
        if (in.size() < 2 && f.params.size() > r && f.params[r] <= 0)
            badFeature(f, "needs a positive radius");
    }
    // @impl 0f87-6b19-79bd-95bb
    /// An arc on two end points keeps its center as far from both.
    int equationCount(const Feature &f, const Evaluator &) const override
    {
        return arc_ && form(f) == 2 ? 1 : 0;
    }
    void residuals(const Feature &f, const Evaluator &ev,
                   double *out) const override
    {
        std::vector<Ref> in = inputs(f);
        Vec2 c{f.params[0], f.params[1]};
        out[0] = (ev.point(in[0]) - c).norm() - (ev.point(in[1]) - c).norm();
    }
    /// Puts the center of an arc on two end points on their bisector,
    /// nearest to where it was given (by default, their middle).
    void complete(Feature &f, const Evaluator &ev) const override
    {
        if (!arc_ || form(f) != 2 || f.params.size() != 2)
            return;
        std::vector<Ref> in = inputs(f);
        Vec2 p = ev.point(in[0]), q = ev.point(in[1]);
        Vec2 m = (p + q) * 0.5, d = q - p;
        Vec2 c{f.params[0], f.params[1]};
        Vec2 n{-d.y, d.x};
        double nn = n.dot(n);
        Vec2 on = nn < 1e-24 ? m : m + n * ((c - m).dot(n) / nn);
        f.params = {on.x, on.y};
    }
    // @impl 0f87-6b19-6d53-fe35
    /// An angle moves the arc's end by its arc length at the radius.
    std::vector<double> displacementWeights(
        const Feature &f, const Evaluator &ev) const override
    {
        std::vector<double> w = FeatureType::displacementWeights(f, ev);
        double r = std::abs(circle(f, ev).radius);
        std::vector<ParamSpec> specs = params(f);
        for (std::size_t i = 0; i < w.size(); ++i)
            if (specs[i].kind == ValueKind::Angle)
                w[i] = toRadians(1) * r;
        return w;
    }
    void transform(Feature &f, const Affine &m) const override
    {
        std::size_t n = form(f);
        if (n == 3) { // its points move; a mirror reverses the turn
            if (m.mirrors())
                std::swap(f.refs[firstInput(f) + 1],
                          f.refs[firstInput(f) + 2]);
            return;
        }
        if (n == 2) {
            Vec2 c = m.apply({f.params[0], f.params[1]});
            f.params = {c.x, c.y};
            if (m.mirrors())
                std::swap(f.refs[firstInput(f)], f.refs[firstInput(f) + 1]);
            return;
        }
        std::size_t k = 0;
        if (n == 0) {
            Vec2 c = m.apply({f.params[0], f.params[1]});
            f.params[0] = c.x;
            f.params[1] = c.y;
            k = 2;
        }
        if (arc_) {
            auto turn = [&](double deg) {
                return angleOf(m.linear({std::cos(toRadians(deg)),
                                         std::sin(toRadians(deg))}));
            };
            // The turn is kept as it is: an angle alone is known but for
            // whole turns. A mirror makes the end the start.
            const double start = f.params[k + 1];
            const double end = endAfter(start, f.params[k + 2]);
            f.params[k + 1] = turn(m.mirrors() ? end : start);
            f.params[k + 2] = f.params[k + 1] + (end - start);
        }
    }
    Shape shape(const Feature &) const override { return Shape::Circle; }
    // @impl 0f87-6b19-659b-a7c4
    Circle circle(const Feature &f, const Evaluator &ev) const override
    {
        std::vector<Ref> in = inputs(f);
        if (in.size() == 3) {
            Circle c = ev.circle(in[0]);
            c.arc = true;
            c.start = normalDegrees(angleOf(ev.point(in[1]) - c.center));
            c.end = normalDegrees(angleOf(ev.point(in[2]) - c.center));
            if (c.end <= c.start)
                c.end += 360;
            return c;
        }
        if (in.size() == 2) {
            Circle c;
            c.arc = true;
            c.center = {f.params[0], f.params[1]};
            Vec2 p = ev.point(in[0]), q = ev.point(in[1]);
            c.radius = (p - c.center).norm();
            c.start = normalDegrees(angleOf(p - c.center));
            c.end = normalDegrees(angleOf(q - c.center));
            if (c.end <= c.start)
                c.end += 360;
            return c;
        }
        Circle c;
        std::size_t k = 0;
        if (in.empty()) {
            c.center = {f.params[0], f.params[1]};
            k = 2;
        } else {
            c.center = ev.point(in[0]);
        }
        c.radius = f.params[k];
        c.arc = arc_;
        if (arc_) {
            c.start = f.params[k + 1];
            c.end = endAfter(c.start, f.params[k + 2]);
        }
        return c;
    }
    std::vector<std::string> vertices(const Feature &) const override
    {
        if (arc_)
            return {"center", "start", "end", "middle"};
        return {"center"};
    }
    Vec2 vertex(const Feature &f, const std::string &which,
                const Evaluator &ev) const override
    {
        Circle c = circle(f, ev);
        if (which == "center")
            return c.center;
        if (arc_ && which == "start")
            return pointAt(c, c.start);
        if (arc_ && which == "end")
            return pointAt(c, c.end);
        if (arc_ && which == "middle")
            return pointAt(c, (c.start + c.end) / 2);
        return FeatureType::vertex(f, which, ev);
    }
    // @impl 0f87-6b19-79bc-8614
    std::optional<Ref> vertexPoint(const Feature &f,
                                   const std::string &which) const override
    {
        std::vector<Ref> in = inputs(f);
        std::size_t ends = in.size() == 3 ? 1 : 0;
        if (which == "center" && in.size() == 1)
            return in[0];
        if (which == "center" && in.size() == 3)
            return Ref{in[0].id, "center"};
        if (arc_ && in.size() >= 2 && which == "start")
            return in[ends];
        if (arc_ && in.size() >= 2 && which == "end")
            return in[ends + 1];
        return std::nullopt;
    }

private:
    bool arc_;
};

// @impl 0f87-6b19-659b-a7c4
class GuideType : public FeatureType {
public:
    std::string name() const override { return "guide"; }
    std::vector<PropSpec> props() const override
    {
        return {{"orientation", PropKind::Text, "Which way it goes",
                 {"horizontal", "vertical"}}};
    }
    std::string description() const override
    {
        return "A guide dragged from a ruler: props.orientation "
               "horizontal (at y = position) or vertical (at x = "
               "position)";
    }
    Role role(const Feature &) const override { return Role::Guide; }
    std::vector<ParamSpec> params(const Feature &) const override
    {
        return {{"position", ValueKind::Length}};
    }
    void validate(const Feature &f, const Evaluator &) const override
    {
        expectRefs(f, 0, 0);
        std::string o = f.props.value("orientation", "");
        if (o != "horizontal" && o != "vertical")
            badFeature(f, "needs props.orientation horizontal or "
                          "vertical");
    }
    Shape shape(const Feature &) const override { return Shape::Line; }
    Line line(const Feature &f, const Evaluator &) const override
    {
        double v = f.params[0];
        if (f.props.value("orientation", "") == "horizontal")
            return {{0, v}, {1, v}, true};
        return {{v, 0}, {v, 1}, true};
    }
};

// @impl 0f87-6b19-659b-a7c4
// @impl 0f87-6b19-76fd-a884
class TextType : public FeatureType {
public:
    std::string name() const override { return "text"; }
    std::vector<PropSpec> props() const override
    {
        return {{"text", PropKind::Text, "What it says"},
                {"position", PropKind::Place,
                 "Where it is; the origin by default"}};
    }
    std::string description() const override
    {
        return "A text annotation: props.text at props.position [x, y], "
               "the origin by default, free or with a leader to one input "
               "feature";
    }
    Role role(const Feature &) const override
    {
        return Role::Annotation;
    }
    std::vector<ParamSpec> params(const Feature &) const override
    {
        return {};
    }
    void validate(const Feature &f, const Evaluator &) const override
    {
        expectRefs(f, 0, 1);
        if (!f.props.contains("text") || !f.props["text"].is_string())
            badFeature(f, "needs props.text");
    }
};

/// The anonymous feature recording a cut, split or relimit: its inputs
/// are the feature cut and the cutter, if any; the parts have it as
/// their first input.
// @impl 0f87-6b19-72c5-40cd
class CutType : public FeatureType {
public:
    std::string name() const override { return "cut"; }
    std::string description() const override
    {
        return "The anonymous record of a split, cut or relimit; made "
               "by those commands";
    }
    Role role(const Feature &) const override { return Role::Geometry; }
    std::vector<ParamSpec> params(const Feature &) const override
    {
        return {};
    }
    void validate(const Feature &f, const Evaluator &) const override
    {
        expectRefs(f, 1, 2);
        if (!f.anonymous)
            badFeature(f, "is anonymous");
    }
};

} // namespace

void registerGeometry(Registry &registry)
{
    registry.addFeatureType(std::make_unique<PointType>());
    registry.addFeatureType(std::make_unique<LineType>());
    registry.addFeatureType(std::make_unique<CircularType>(false));
    registry.addFeatureType(std::make_unique<CircularType>(true));
    registry.addFeatureType(std::make_unique<GuideType>());
    registry.addFeatureType(std::make_unique<TextType>());
    registry.addFeatureType(std::make_unique<CutType>());
}

} // namespace dp::basic
