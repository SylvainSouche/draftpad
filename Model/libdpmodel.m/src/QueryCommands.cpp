// The commands that ask: vertices, the solver, what the plugins provide.
#include "CoreCommands.h"

#include <dp/CommandArgs.h>
#include <dp/Document.h>
#include <dp/Error.h>
#include <dp/Evaluator.h>
#include <dp/FeatureType.h>
#include <dp/Registry.h>
#include <dp/Schema.h>
#include <dp/Session.h>

#include <map>
#include <optional>

namespace dp {

namespace arg = schema;

namespace {

std::optional<Vec2> intersect(const Line &a, const Line &b)
{
    Vec2 da = a.q - a.p, db = b.q - b.p;
    double den = da.cross(db);
    if (std::abs(den) < 1e-12)
        return std::nullopt;
    double t = (b.p - a.p).cross(db) / den;
    return a.p + da * t;
}

// @impl 0f87-6b19-659a-0017
/// vertex.eval
json evalVertex(Session &s, const json &p)
{
    const Document &doc = s.document();
    Evaluator ev(doc);
    std::string call = required(p, "call");
    const json &args = required(p, "args");
    Vec2 v;
    if (call == "intersect") {
        if (args.size() != 2)
            throw Error("bad-params", "intersect takes 2 lines");
        auto at = intersect(ev.line(refArg(doc, args[0])),
                            ev.line(refArg(doc, args[1])));
        if (!at)
            throw Error("no-intersection",
                        "the lines are parallel");
        v = *at;
    } else {
        if (args.size() != 1)
            throw Error("bad-params", call + " takes 1 feature");
        v = ev.point(Ref{featureArg(doc, args[0]), call});
    }
    return json{{"x", v.x}, {"y", v.y}};
}

/// solver.solve
json solve(Session &s, const json &)
{
    return solveReportToJson(s.solve());
}

json describeProp(const PropSpec &spec)
{
    static const std::map<PropKind, const char *> kinds = {
        {PropKind::Flag, "boolean"},
        {PropKind::Number, "number"},
        {PropKind::Text, "string"},
        {PropKind::Place, "[x, y]"}};
    json out = {{"name", spec.name},
                {"kind", kinds.at(spec.kind)},
                {"description", spec.description}};
    if (!spec.choices.empty())
        out["choices"] = spec.choices;
    return out;
}

/// types.list
json listTypes(Session &s, const json &)
{
    json list = json::array();
    for (const FeatureType *t : s.registry().featureTypes()) {
        json props = json::array();
        for (const PropSpec &spec : t->props())
            props.push_back(describeProp(spec));
        list.push_back({{"name", t->name()},
                        {"description", t->description()},
                        {"props", props}});
    }
    return list;
}

/// tools.list
json listTools(Session &s, const json &)
{
    json list = json::array();
    for (const json &t : s.registry().tools())
        list.push_back(t);
    return list;
}

} // namespace

void addQueryCommands(Registry &r)
{
    r.addCommand(
        "vertex.eval",
        "Evaluates a vertex by its call: center, start or end of one feature, "
        "or intersect of two lines",
        arg::object({{"call", arg::text(
                         "center, start, end or another vertex of a feature, "
                         "or intersect")},
                     {"args", arg::features("The feature, or the two lines")}},
                    {"call", "args"}),
        Access::Reads, evalVertex);
    r.addCommand(
        "solver.solve", "Solves the constraints and reports the state",
        arg::object(), Access::Edits, solve);
    r.addCommand(
        "types.list",
        "Lists the feature types the plugins provide, with their properties",
        arg::object(), Access::Reads, listTypes);
    r.addCommand(
        "tools.list",
        "Lists the tools the plugins provide: how a GUI makes features of "
        "their types from clicks, as constraint or annotation toolbar buttons",
        arg::object(), Access::Reads, listTools);
}

} // namespace dp
