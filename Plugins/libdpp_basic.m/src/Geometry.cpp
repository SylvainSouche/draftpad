// Geometry types of the basic plugin.
#include "Basic.h"

#include <cmath>

namespace dp::basic {

namespace {

void expectPoint(const Feature &f, const Evaluator &ev, const Ref &r)
{
    if (ev.shape(r) != Shape::Point)
        badFeature(f, "needs a point as input");
}

// @impl 0f87-6b19-659b-a7c4
class PointType : public FeatureType {
public:
    std::string name() const override { return "point"; }
    std::string description() const override
    {
        return "A point at x, y";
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
        expectRefs(f, 2, 2);
        expectPoint(f, ev, f.refs[0]);
        expectPoint(f, ev, f.refs[1]);
    }
    Shape shape(const Feature &) const override { return Shape::Line; }
    Line line(const Feature &f, const Evaluator &ev) const override
    {
        return {ev.point(f.refs[0]), ev.point(f.refs[1]),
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
};

/// Circles and arcs share one circular geometry. Defined by its center
/// point, a circle has that point as input; otherwise its center is
/// its own, and a vertex.
class CircularType : public FeatureType {
public:
    explicit CircularType(bool arc) : arc_(arc) {}

    std::string name() const override { return arc_ ? "arc" : "circle"; }
    std::string description() const override
    {
        return arc_ ? "An arc of center cx, cy (or a center point "
                      "reference), radius r, counterclockwise from start "
                      "to end degrees"
                    : "A circle of center cx, cy (or a center point "
                      "reference) and radius r";
    }
    Role role(const Feature &) const override { return Role::Geometry; }
    std::vector<ParamSpec> params(const Feature &f) const override
    {
        std::vector<ParamSpec> p;
        if (f.refs.empty())
            p = {{"cx", ValueKind::Length}, {"cy", ValueKind::Length}};
        p.push_back({"r", ValueKind::Length});
        if (arc_) {
            p.push_back({"start", ValueKind::Angle});
            p.push_back({"end", ValueKind::Angle});
        }
        return p;
    }
    void validate(const Feature &f, const Evaluator &ev) const override
    {
        expectRefs(f, 0, 1);
        if (!f.refs.empty())
            expectPoint(f, ev, f.refs[0]);
        std::size_t r = f.refs.empty() ? 2 : 0;
        if (f.params.size() > r && f.params[r] <= 0)
            badFeature(f, "needs a positive radius");
    }
    // @impl 0f87-6b19-6d53-fe35
    /// An angle moves the arc's end by its arc length at the radius.
    std::vector<double> displacementWeights(
        const Feature &f, const Evaluator &ev) const override
    {
        std::vector<double> w = FeatureType::displacementWeights(f, ev);
        double r = std::abs(circle(f, ev).radius);
        for (std::size_t i = 0; i < w.size(); ++i)
            if (params(f)[i].kind == ValueKind::Angle)
                w[i] = toRadians(1) * r;
        return w;
    }
    Shape shape(const Feature &) const override { return Shape::Circle; }
    // @impl 0f87-6b19-659b-a7c4
    Circle circle(const Feature &f, const Evaluator &ev) const override
    {
        Circle c;
        std::size_t k = 0;
        if (f.refs.empty()) {
            c.center = {f.params[0], f.params[1]};
            k = 2;
        } else {
            c.center = ev.point(f.refs[0]);
        }
        c.radius = f.params[k];
        c.arc = arc_;
        if (arc_) {
            c.start = f.params[k + 1];
            c.end = f.params[k + 2];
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

private:
    bool arc_;
};

// @impl 0f87-6b19-659b-a7c4
class GuideType : public FeatureType {
public:
    std::string name() const override { return "guide"; }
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
class TextType : public FeatureType {
public:
    std::string name() const override { return "text"; }
    std::string description() const override
    {
        return "A text annotation: props.text at props.position [x, y], "
               "free or with a leader to one referenced feature";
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

} // namespace

void registerGeometry(Registry &registry)
{
    registry.addFeatureType(std::make_unique<PointType>());
    registry.addFeatureType(std::make_unique<LineType>());
    registry.addFeatureType(std::make_unique<CircularType>(false));
    registry.addFeatureType(std::make_unique<CircularType>(true));
    registry.addFeatureType(std::make_unique<GuideType>());
    registry.addFeatureType(std::make_unique<TextType>());
}

} // namespace dp::basic
