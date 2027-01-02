// The commands on features of any type: made, read, changed, deleted.
#include "CoreCommands.h"
#include "Describe.h"

#include <dp/CommandArgs.h>
#include <dp/Document.h>
#include <dp/Error.h>
#include <dp/Evaluator.h>
#include <dp/Registry.h>
#include <dp/Schema.h>
#include <dp/Session.h>
#include <dp/Solver.h>

#include <algorithm>
#include <functional>
#include <set>

namespace dp {

namespace arg = schema;

namespace {

// @impl 0f87-6b22-88ef-7110
/// The parts of a feature, as the faces of a wall, go where it goes:
/// on its layer, hidden and active with it.
void followParts(Document &doc, const Feature &f)
{
    for (Id id : doc.dependents(f.id)) {
        Feature part = doc.get(id);
        if (!doc.typeOf(part).isPart(part))
            continue;
        part.layer = f.layer;
        part.hidden = f.hidden;
        part.active = f.active;
        doc.replace(part);
        followParts(doc, part);
    }
}

/// Reads params given as an array or an object by name.
std::vector<double> paramsArg(const Document &doc, const Feature &f,
                              const json &arg)
{
    std::vector<ParamSpec> specs = doc.typeOf(f).params(f);
    std::vector<double> v = f.params;
    v.resize(specs.size(), 0.0);
    if (arg.is_array()) {
        if (arg.size() != specs.size())
            throw Error("bad-params",
                        "a " + f.type + " takes " +
                            std::to_string(specs.size()) + " params");
        for (std::size_t i = 0; i < specs.size(); ++i)
            v[i] = valueArg(arg[i], specs[i].kind, doc.unit());
    } else if (arg.is_object()) {
        for (const auto &[key, value] : arg.items()) {
            std::size_t i = 0;
            while (i < specs.size() && specs[i].name != key)
                ++i;
            if (i == specs.size())
                throw Error("bad-params",
                            "a " + f.type + " has no param " + key);
            v[i] = valueArg(value, specs[i].kind, doc.unit());
        }
    } else if (!arg.is_null()) {
        throw Error("bad-params", "params are an array or an object");
    }
    return v;
}

json propsArg(const Document &doc, const Feature &f, const json &arg)
{
    if (!arg.is_object())
        throw Error("bad-params", "props are an object");
    json props = f.props;
    for (const auto &[key, value] : arg.items())
        props[key] = value;
    for (const auto &[key, kind] : doc.typeOf(f).valueProps(f))
        if (props.contains(key) && props[key].is_string())
            props[key] = valueArg(props[key], kind, doc.unit());
    Feature given = f;
    given.props = props;
    doc.typeOf(f).checkProps(given); // before anything reads them
    return props;
}

// @impl 0f87-6b21-2140-d6f3
/// The props of a feature being changed. What an annotation measures is
/// its value, not to be given; as it becomes a constraint, it holds
/// what it measured unless it is given a value.
json editedProps(const Document &doc, const Feature &f, const json &arg)
{
    Feature edited = f;
    edited.props = propsArg(doc, f, arg);
    const FeatureType &t = doc.typeOf(f);
    if (t.role(f) != Role::Annotation)
        return edited.props;
    std::optional<double> measure;
    try {
        measure = t.measure(f, Evaluator(doc));
    } catch (const Error &) {
        // degenerate geometry: nothing to measure
    }
    if (!measure)
        return edited.props;
    if (t.role(edited) == Role::Annotation) {
        if (arg.contains("value"))
            throw Error("measured-value",
                        f.name + " is an annotation: its value is what it "
                                 "measures; make it a constraint to set it");
    } else if (!arg.contains("value")) {
        edited.props["value"] = *measure;
    }
    return edited.props;
}

/// Refuses the value just given to a constraint if it does not hold,
/// saying what blocks it. @p before are the constraints that were
/// already over-constrained.
void requireValue(const Session &s, const Feature &f,
                  const std::vector<Id> &before)
{
    const Document &doc = s.document();
    if (s.lastSolve().converged)
        return;
    auto blocking = Solver::blocking(doc, f.id);
    if (!blocking)
        return;
    // A value out of reach rather than in conflict, such as a side
    // longer than the two others: what the solve could not reconcile.
    if (blocking->empty())
        for (Id id : s.lastSolve().overConstraints)
            if (id != f.id &&
                std::find(before.begin(), before.end(), id) == before.end())
                blocking->push_back(id);
    // The constraints by name; a point kept on something has none, and
    // is told only when nothing else is in the way.
    std::string names;
    json ids = json::array();
    const std::size_t shown = 4;
    std::size_t named = 0;
    for (Id id : *blocking) {
        const Feature &b = doc.get(id);
        ids.push_back(idToString(id));
        if (b.anonymous || b.name.empty())
            continue;
        if (named++ < shown)
            names += (names.empty() ? "" : ", ") + b.name;
    }
    if (named > shown)
        names += " and " + std::to_string(named - shown) + " more";
    if (named == 0 && !blocking->empty())
        names = "what its points are attached to";
    throw Error("value-blocked",
                f.name + " keeps its value: " +
                    (names.empty() ? std::string("the new one is impossible")
                                   : "the new one conflicts with " + names),
                {{"conflicts", ids}});
}

std::vector<Ref> refsArg(const Document &doc, const json &arg)
{
    std::vector<Ref> refs;
    if (!arg.is_array())
        throw Error("bad-params", "refs are an array");
    for (const json &r : arg)
        refs.push_back(refArg(doc, r));
    return refs;
}

/// The inputs of a feature, as its commands take them.
json inputs()
{
    return arg::list(
        json::object(),
        "What it is built on or acts on, in order. A point input is [x, "
        "y] for a new point, a feature, a vertex such as \"end(Line1)\", "
        "\"intersect(A,B)\", {on, at} for a point on a curve, or a frame "
        "reference such as {\"frame\": \"origin\"}");
}

/// Whether they solve, as they take it.
json solving()
{
    return arg::flag(
        "Whether to solve the drawing, the default; false, in a script that "
        "makes many features, leaves it to the next command that solves, or "
        "to the script's end");
}

/// feature.create
json createFeature(Session &s, const json &p)
{
    Document &doc = s.document();
    Feature f;
    f.type = required(p, "type").get<std::string>();
    doc.typeOf(f);
    f.name = p.value("name", std::string());
    f.anonymous = p.value("anonymous", false);
    f.construction = p.value("construction", false);
    if (p.contains("layer"))
        f.layer = layerArg(doc, p.at("layer"));
    if (p.contains("refs"))
        f.refs = inputsArg(doc, p.at("refs"));
    if (p.contains("anchors"))
        f.anchors = refsArg(doc, p.at("anchors"));
    if (p.contains("props"))
        f.props = propsArg(doc, f, p.at("props"));
    f.params = paramsArg(doc, f, p.value("params", json()));
    if (p.contains("attributes"))
        f.attributes = attributesArg(doc, p.at("attributes"));
    if (p.contains("style"))
        f.style = styleArg(s, f, json::object(), p.at("style"));
    doc.typeOf(f).complete(f, Evaluator(doc));
    // @impl 0f87-6b19-6d53-fe35
    // The inputs of a new constraint give way, last-given first.
    std::vector<Id> preferred;
    for (auto r = f.refs.rbegin(); r != f.refs.rend(); ++r)
        if (r->id != 0)
            preferred.push_back(r->id);
    Id id = doc.add(std::move(f));
    const Feature &added = doc.get(id);
    if (!p.value("solve", true)) {
        s.solveLater();
        return describe(s, added);
    }
    auto kept = doc.typeOf(added).kept(added, Evaluator(doc));
    s.solve({}, preferred, {kept.begin(), kept.end()});
    json j = describe(s, doc.get(id));
    j["solve"] = solveSummary(s);
    return j;
}

/// feature.get
json getFeature(Session &s, const json &p)
{
    Id id = featureArg(s.document(), required(p, "id"));
    return describe(s, s.document().get(id));
}

/// feature.list
json listFeatures(Session &s, const json &p)
{
    const Document &doc = s.document();
    const Evaluator ev(doc);
    json list = json::array();
    for (const auto &[id, f] : doc.features()) {
        if (p.contains("type") && p.at("type") != f.type)
            continue;
        const char *role = roleName(doc.typeOf(f).role(f));
        if (p.contains("role") && p.at("role") != role)
            continue;
        list.push_back(describe(s, f, ev));
    }
    return list;
}

// @impl 0f87-6b19-dcd4-59e2
// A drag: what is moved is held, the rest follows as far as the
// constraints let it; an anonymous point moved stays anonymous.
/// feature.move
json moveFeatures(Session &s, const json &p)
{
    Document &doc = s.document();
    const json by = required(p, "by");
    if (!by.is_array() || by.size() != 2 || !by[0].is_number() ||
        !by[1].is_number())
        throw Error("bad-params", "by is [dx, dy]");
    const double dx = by[0], dy = by[1];
    std::set<Id> moved;
    auto movePoint = [&](Id id) {
        if (!moved.insert(id).second)
            return;
        Feature f = doc.get(id);
        f.params[0] += dx;
        f.params[1] += dy;
        doc.replace(f);
    };
    std::set<Id> asked;
    for (const json &arg : required(p, "ids"))
        asked.insert(featureArg(doc, arg));
    std::function<void(Id)> move = [&](Id id) {
        const Feature &f = doc.get(id);
        // @impl 0f87-6b23-d30e-854b
        // An opening slides in its wall; moved with it, it goes
        // where it goes.
        Feature slid = f;
        if (doc.typeOf(f).drag(slid, {dx, dy}, Evaluator(doc))) {
            if (!asked.count(f.refs.at(0).id) &&
                moved.insert(id).second)
                doc.replace(slid);
            return;
        }
        if (f.type == "point") {
            movePoint(f.id);
        } else if (f.type == "guide") {
            if (!moved.insert(f.id).second)
                return;
            Feature g = f;
            g.params[0] += g.props.value("orientation", "") ==
                                   "vertical"
                               ? dx
                               : dy;
            doc.replace(g);
        } else {
            // @impl 0f87-6b22-88ef-7110
            // A wall moves with its line, a face with its wall.
            const bool built =
                doc.typeOf(f).isPart(f) ||
                !doc.typeOf(f).areas(f, Evaluator(doc)).empty();
            for (const Ref &r : f.refs)
                if (r.vertex.empty() && r.id != 0)
                    if (const Feature *q = doc.find(r.id);
                        q && (built || q->type == "point"))
                        move(q->id);
            moved.insert(id);
        }
    };
    for (Id id : asked)
        move(id);
    s.solve(moved);
    json ids = json::array();
    for (Id id : moved)
        ids.push_back(idToString(id));
    return json{{"moved", ids}, {"solve", solveSummary(s)}};
}

// @impl 0f87-6b19-659a-5e4b
// @impl 0f87-6b19-9bad-e2a3
// The id selects the feature: it is never edited.
/// feature.set
json setFeature(Session &s, const json &p)
{
    Document &doc = s.document();
    Feature f = doc.get(featureArg(doc, required(p, "id")));
    bool changed = false;
    // @impl 0f87-6b19-f781-c154
    // Another layer of its tab; to another tab, cut and paste.
    if (p.contains("layer")) {
        Id layer = layerArg(doc, p.at("layer"));
        if (doc.tabOfLayer(layer) != doc.tabOf(f))
            throw Error("other-tab",
                        "a feature changes layer within its tab; "
                        "cut and paste it to another tab");
        f.layer = layer;
    }
    if (p.contains("refs")) {
        f.refs = inputsArg(doc, p.at("refs"));
        changed = true;
    }
    if (p.contains("anchors")) {
        f.anchors = refsArg(doc, p.at("anchors"));
        changed = true;
    }
    if (p.contains("props")) {
        f.props = editedProps(doc, f, p.at("props"));
        changed = true;
    }
    if (p.contains("params") || p.contains("refs")) {
        f.params = paramsArg(doc, f, p.value("params", json()));
        changed = true;
    }
    if (p.contains("construction"))
        f.construction = p.at("construction");
    if (p.contains("active"))
        f.active = p.at("active");
    if (p.contains("hidden"))
        f.hidden = p.at("hidden");
    if (p.contains("name")) {
        f.name = p.at("name");
        changed = true;
    }
    if (f.anonymous && changed) {
        f.anonymous = false;
        if (f.name.empty())
            f.name = doc.uniqueName(f.type);
    }
    doc.replace(f);
    followParts(doc, f);
    if (!p.value("solve", true) && !p.value("strict", false)) {
        s.solveLater();
        return describe(s, doc.get(f.id));
    }
    // @impl 0f87-6b19-659a-5e4b
    // The rest follows what was edited, and an edited constraint
    // keeps what it does not measure.
    auto kept = doc.typeOf(f).kept(f, Evaluator(doc));
    const std::vector<Id> before = s.lastSolve().overConstraints;
    s.solve({f.id}, {}, {kept.begin(), kept.end()});
    if (p.value("strict", false))
        requireValue(s, f, before);
    json j = describe(s, doc.get(f.id));
    j["solve"] = solveSummary(s);
    return j;
}

/// feature.deleteCheck
json checkDeletion(Session &s, const json &p)
{
    const Document &doc = s.document();
    json conflicts;
    doc.deletionOf(idsArg(doc, p), conflicts);
    return json{{"conflicts", conflicts}};
}

// @impl 0f87-6b1a-a49c-c727
/// feature.hide
json hideFeatures(Session &s, const json &p)
{
    Document &doc = s.document();
    std::set<Id> points;
    json hidden = json::array(), shown = json::array();
    for (Id id : idsArg(doc, p)) {
        Feature f = doc.get(id);
        f.hidden = p.contains("hidden") ? p.at("hidden").get<bool>()
                                        : !f.hidden;
        (f.hidden ? hidden : shown).push_back(idToString(id));
        for (const Ref &r : f.refs)
            if (r.id != 0 && doc.get(r.id).anonymous)
                points.insert(r.id);
        doc.replace(f);
        followParts(doc, f);
    }
    for (Id id : points) {
        Feature pt = doc.get(id);
        bool all = true;
        for (Id user : doc.dependents(id))
            all = all && doc.get(user).hidden;
        if (pt.hidden != all) {
            pt.hidden = all;
            doc.replace(std::move(pt));
        }
    }
    return json{{"hidden", hidden}, {"shown", shown}};
}

// @impl 0f87-6b19-659a-5e4b
/// feature.delete
json removeFeatures(Session &s, const json &p)
{
    Document &doc = s.document();
    return deleteFeatures(doc, idsArg(doc, p), p);
}

/// What makes and tells features.
void addReadingCommands(Registry &r)
{
    r.addCommand(
        "feature.create",
        "Creates a feature of any type: geometry, constraint, annotation or "
        "guide",
        arg::object({{"type", arg::text("Its type, one of types.list")},
                     {"name", arg::text("Its name; TypeN by default")},
                     {"anonymous", arg::flag(
                         "Whether it is an unnamed point, gone with what uses "
                         "it")},
                     {"construction", arg::flag(
                         "Whether it only helps to build the drawing")},
                     {"params", arg::any(
                         "Its own values, as an array in order or an object by "
                         "name: a point has x and y, a circle its radius")},
                     {"refs", inputs()},
                     {"anchors", arg::list(json::object(),
                         "What a point is kept on: curves, vertices")},
                     {"props", arg::mapping(
                         "The properties of its type: the value and constraint "
                         "flag of a dimension, the text of a note")},
                     {"attributes", arg::list({{"type", "object"}},
                         "Custom attributes, {name, type, value} each, as "
                         "attribute.set takes them")},
                     {"style", arg::mapping(
                         "Its graphics, as feature.style takes them")},
                     {"layer", arg::text(
                         "The layer it goes on, by id or name; the current one "
                         "by default")},
                     {"solve", solving()}},
                    {"type"}),
        Access::Adds, createFeature);
    r.addCommand(
        "feature.get", "Describes a feature",
        arg::object({{"id", arg::feature()}}, {"id"}),
        Access::Reads, getFeature);
    r.addCommand(
        "feature.list", "Lists the features, in creation order",
        arg::object({{"type", arg::text(
                         "Only those of this type, one of types.list")},
                     {"role", arg::oneOf(
                         {"geometry", "constraint", "annotation", "guide"},
                         "Only those of this role")}}),
        Access::Reads, listFeatures);
}

/// What changes, hides and deletes them.
void addEditingCommands(Registry &r)
{
    r.addCommand(
        "feature.move",
        "Moves features by [dx, dy]: points, the points a feature is built on, "
        "guides across; the rest of the drawing follows",
        arg::object({{"ids", arg::features()},
                     {"by", arg::position("The move, [dx, dy]")}},
                    {"ids", "by"}),
        Access::Edits, moveFeatures);
    r.addCommand(
        "feature.set",
        "Changes a feature's name, params, refs, props, flags or layer (within "
        "its tab); an anonymous point that is changed becomes a real point. "
        "The value of an annotation is what it measures and is not set. strict "
        "refuses a value that the other constraints do not allow, naming them, "
        "instead of keeping it unsatisfied",
        arg::object({{"id", arg::feature()},
                     {"strict", arg::flag(
                         "Whether to refuse a value the other constraints do "
                         "not allow")},
                     {"name", arg::text("A new name")},
                     {"params", arg::any(
                         "New values of its own, as an array in order or an "
                         "object by name")},
                     {"refs", inputs()},
                     {"anchors", arg::list(json::object(),
                         "What the point is kept on: curves, vertices")},
                     {"props", arg::mapping(
                         "The properties to change; the others stay")},
                     {"construction", arg::flag(
                         "Whether it only helps to build the drawing")},
                     {"active", arg::flag("Whether it is solved and drawn")},
                     {"hidden", arg::flag(
                         "Whether it is in the hidden world")},
                     {"layer", arg::text("A layer of its tab, by id or name")},
                     {"solve", solving()}},
                    {"id"}),
        Access::Edits, setFeature);
    r.addCommand(
        "feature.deleteCheck",
        "Lists the conflicts that deleting features would leave to resolve: "
        "the features depending on them",
        arg::object({{"ids", arg::features()}}, {"ids"}),
        Access::Reads, checkDeletion);
    r.addCommand(
        "feature.hide",
        "Hides or shows features: a hidden one is drawn, and offered to a "
        "click, only in the hidden world. Without hidden, each one switches. "
        "The anonymous points they use follow: hidden when everything that "
        "uses them is",
        arg::object({{"ids", arg::features()},
                     {"hidden", arg::flag(
                         "True to hide them, false to show them")}}, {"ids"}),
        Access::Edits, hideFeatures);
    r.addCommand(
        "feature.delete",
        "Deletes features, resolving the features that depend on them (the "
        "conflicts of feature.deleteCheck): with cascade, they are deleted "
        "too; in resolve, each one by id gets {delete: true}, {refs: [...]} "
        "(all its new inputs) or {replace: {old: new}}. Unresolved conflicts "
        "fail the whole deletion, which then changes nothing",
        arg::object({{"ids", arg::features()},
                     {"cascade", arg::cascade()},
                     {"resolve", arg::resolve()}}, {"ids"}),
        Access::Edits, removeFeatures);
}

} // namespace

void addFeatureCommands(Registry &r)
{
    addReadingCommands(r);
    addEditingCommands(r);
}

} // namespace dp
