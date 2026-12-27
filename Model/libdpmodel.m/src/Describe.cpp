// Features as the commands give them, and what several commands read of
// them.
#include "Describe.h"

#include <dp/CommandArgs.h>
#include <dp/Document.h>
#include <dp/Error.h>
#include <dp/Evaluator.h>
#include <dp/FeatureType.h>
#include <dp/Serializer.h>
#include <dp/Session.h>

#include <algorithm>

namespace dp {

using json = nlohmann::json;

// Several features described at one time share an evaluator.
json describe(const Session &s, const Feature &f, const Evaluator &ev)
{
    const Document &doc = s.document();
    const FeatureType &t = doc.typeOf(f);
    json j = featureToJson(f);
    j["role"] = roleName(t.role(f));
    if (const Tab *tab = doc.tabOf(f))
        j["tab"] = idToString(tab->id);
    json names = json::array();
    for (const ParamSpec &p : t.params(f))
        names.push_back(p.name);
    j["paramNames"] = names;
    auto st = s.lastSolve().states.find(f.id);
    if (st != s.lastSolve().states.end())
        j["state"] = dofStateName(st->second);
    try {
        if (auto m = t.measure(f, ev))
            j["measure"] = *m;
        json vertices = json::object();
        for (const std::string &v : t.vertices(f)) {
            Vec2 p = t.vertex(f, v, ev);
            vertices[v] = {p.x, p.y};
        }
        if (!vertices.empty())
            j["vertices"] = vertices;
        // @impl 0f87-6b22-88ef-7110
        json areas = json::array();
        for (const std::vector<Vec2> &a : t.areas(f, ev)) {
            json polygon = json::array();
            for (Vec2 p : a)
                polygon.push_back({p.x, p.y});
            areas.push_back(std::move(polygon));
        }
        if (!areas.empty())
            j["areas"] = areas;
        // @impl 0f87-6b23-d30e-854b
        if (std::string why = t.problem(f, ev); f.active && !why.empty())
            j["problem"] = why;
    } catch (const Error &) {
        // degenerate geometry: nothing to measure
    }
    return j;
}

json describe(const Session &s, const Feature &f)
{
    return describe(s, f, Evaluator(s.document()));
}

json solveSummary(const Session &s)
{
    const SolveReport &r = s.lastSolve();
    json over = json::array();
    for (Id id : r.overConstraints)
        over.push_back(idToString(id));
    return {{"converged", r.converged},
            {"dof", r.dof},
            {"overConstraints", over}};
}

// @impl 0f87-6b1c-26e7-0de1
/// Attributes given as [{name, type, value}].
std::vector<Attribute> attributesArg(const Document &doc, const json &arg)
{
    if (!arg.is_array())
        throw Error("bad-params", "attributes are an array");
    Feature f;
    for (const json &a : arg) {
        if (!a.is_object() || !a.contains("name") ||
            !a["name"].is_string() || !a.contains("type") ||
            !a["type"].is_string())
            throw Error("bad-params", "an attribute is {name, type, value}");
        std::string name = a["name"];
        if (name.empty() || f.attribute(name))
            throw Error("bad-params", "attribute names are given once, "
                                      "not empty");
        std::string type = a["type"];
        f.attributes.push_back(
            {name, type,
             attributeValue(a.value("value", json()), type, doc.unit())});
    }
    return f.attributes;
}

// @impl 0f87-6b1c-26e7-7408
/// A style changed by the settings given: a null resets one; only
/// geometry and guides have one, only points markers. The symbols it
/// uses are copied into the drawing.
json styleArg(Session &s, const Feature &f, json style, const json &arg)
{
    const Document &doc = s.document();
    const Role role = doc.typeOf(f).role(f);
    if (role != Role::Geometry && role != Role::Guide)
        throw Error("no-style", "only geometry and guides have graphics, "
                                "not a " + f.type);
    if (!arg.is_object())
        throw Error("bad-style", "a style is an object");
    for (const auto &[key, value] : arg.items()) {
        if (value.is_null())
            style.erase(key);
        else
            style[key] = value;
    }
    // @impl 0f87-6b1c-3f2d-be22
    // A marker only while the point is drawn as one.
    if (style.value("point", "") != "svg")
        style.erase("marker");
    if (f.type != "point" &&
        (style.contains("marker") || style.contains("annotation")))
        throw Error("no-style", "only points have markers, not a " +
                                    f.type);
    checkStyle(style);
    for (const std::string &key : symbolKeys(style))
        s.useSymbol(key);
    return style;
}

std::set<Id> idsArg(const Document &doc, const json &params)
{
    std::set<Id> ids;
    const json &arg = required(params, "ids");
    if (!arg.is_array())
        throw Error("bad-params", "ids are an array");
    for (const json &i : arg)
        ids.insert(featureArg(doc, i));
    return ids;
}

} // namespace dp
