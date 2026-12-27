// What a kind of feature does unless its plugin says otherwise.
#include <dp/Error.h>
#include <dp/FeatureType.h>

#include <algorithm>

namespace dp {

namespace {

[[noreturn]] void notA(const Feature &f, const char *what)
{
    throw Error("bad-ref", "a " + f.type + " is not " + what);
}

/// Whether a value is what a property holds.
bool holds(const PropSpec &spec, const nlohmann::json &v)
{
    switch (spec.kind) {
    case PropKind::Flag:
        return v.is_boolean();
    case PropKind::Number:
        return v.is_number();
    case PropKind::Place:
        return v.is_array() && v.size() == 2 && v[0].is_number() &&
               v[1].is_number();
    case PropKind::Text:
        break;
    }
    return v.is_string() &&
           (spec.choices.empty() ||
            std::find(spec.choices.begin(), spec.choices.end(),
                      v.get<std::string>()) != spec.choices.end());
}

/// What a property holds, in words.
std::string wording(const PropSpec &spec)
{
    switch (spec.kind) {
    case PropKind::Flag:
        return "true or false";
    case PropKind::Number:
        return "a number";
    case PropKind::Place:
        return "a place, [x, y]";
    case PropKind::Text:
        break;
    }
    if (spec.choices.empty())
        return "a text";
    std::string out = "one of";
    for (const std::string &c : spec.choices)
        out += (c == spec.choices.front() ? " " : ", ") + c;
    return out;
}

} // namespace

FeatureType::~FeatureType() = default;

ValueKind FeatureType::valueKind(const Feature &) const
{
    return ValueKind::Length;
}

std::vector<std::pair<std::string, ValueKind>>
FeatureType::valueProps(const Feature &f) const
{
    return {{"value", valueKind(f)}};
}

std::vector<PropSpec> FeatureType::props() const { return {}; }

// @impl 0f87-6b30-e7c2-ebe7
void FeatureType::checkProps(const Feature &f) const
{
    if (!f.props.is_object())
        throw Error("bad-feature", "the props of a feature are an object");
    for (const PropSpec &spec : props()) {
        const auto it = f.props.find(spec.name);
        if (it != f.props.end() && !holds(spec, *it))
            throw Error("bad-feature", "props." + spec.name + " of a " +
                                           f.type + " is " + wording(spec) +
                                           ", not " + it->dump());
    }
}

void FeatureType::validate(const Feature &, const Evaluator &) const {}

std::vector<double>
FeatureType::displacementWeights(const Feature &f, const Evaluator &) const
{
    std::vector<double> w;
    for (const ParamSpec &p : params(f))
        w.push_back(p.kind == ValueKind::Angle ? toRadians(1) : 1.0);
    return w;
}

void FeatureType::transform(Feature &f, const Affine &) const
{
    throw Error("not-copyable", "a " + f.type + " cannot be copied");
}

std::optional<Ref> FeatureType::vertexPoint(const Feature &,
                                           const std::string &) const
{
    return std::nullopt;
}

std::vector<std::pair<Id, std::size_t>>
FeatureType::kept(const Feature &, const Evaluator &) const
{
    return {};
}

Shape FeatureType::shape(const Feature &) const { return Shape::None; }

Vec2 FeatureType::point(const Feature &f, const Evaluator &) const
{
    notA(f, "a point");
}

Line FeatureType::line(const Feature &f, const Evaluator &) const
{
    notA(f, "a line");
}

Circle FeatureType::circle(const Feature &f, const Evaluator &) const
{
    notA(f, "a circle");
}

std::vector<std::vector<Vec2>> FeatureType::areas(const Feature &,
                                                  const Evaluator &) const
{
    return {};
}

std::string FeatureType::problem(const Feature &, const Evaluator &) const
{
    return {};
}

bool FeatureType::drag(Feature &, Vec2, const Evaluator &) const
{
    return false;
}

bool FeatureType::isPart(const Feature &) const { return false; }

std::vector<std::string> FeatureType::vertices(const Feature &) const
{
    return {};
}

Vec2 FeatureType::vertex(const Feature &f, const std::string &which,
                         const Evaluator &) const
{
    throw Error("unknown-vertex",
                "a " + f.type + " has no vertex '" + which + "'");
}

int FeatureType::equationCount(const Feature &, const Evaluator &) const
{
    return 0;
}

int FeatureType::impliedEquations(const Feature &, const Evaluator &) const
{
    return 0;
}

void FeatureType::complete(Feature &, const Evaluator &) const {}

void FeatureType::residuals(const Feature &, const Evaluator &,
                            double *) const
{
}

std::vector<Id> FeatureType::dependencies(const Feature &,
                                          const Evaluator &) const
{
    return {};
}

std::optional<double> FeatureType::measure(const Feature &,
                                           const Evaluator &) const
{
    return std::nullopt;
}

} // namespace dp
