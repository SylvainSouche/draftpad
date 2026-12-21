// The core's own commands. Feature types, and the commands specific to
// them, come from plugins; these act on any feature.
#include "Candidates.h"
#include "TabCommands.h"

#include <dp/CommandArgs.h>
#include <dp/Document.h>
#include <dp/Error.h>
#include <dp/Evaluator.h>
#include <dp/Registry.h>
#include <dp/Serializer.h>
#include <dp/Script.h>
#include <dp/Session.h>

#include <algorithm>
#include <functional>
#include <set>

namespace dp {

namespace {

using json = nlohmann::json;

json schema(json properties, json requiredKeys = json::array())
{
    return {{"type", "object"},
            {"properties", std::move(properties)},
            {"required", std::move(requiredKeys)}};
}

const json kString = {{"type", "string"}};
const json kBool = {{"type", "boolean"}};
const json kAny = json::object();
const json kStrings = {{"type", "array"}, {"items", kString}};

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

std::vector<Ref> refsArg(const Document &doc, const json &arg)
{
    std::vector<Ref> refs;
    if (!arg.is_array())
        throw Error("bad-params", "refs are an array");
    for (const json &r : arg)
        refs.push_back(refArg(doc, r));
    return refs;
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

std::optional<Vec2> intersect(const Line &a, const Line &b)
{
    Vec2 da = a.q - a.p, db = b.q - b.p;
    double den = da.cross(db);
    if (std::abs(den) < 1e-12)
        return std::nullopt;
    double t = (b.p - a.p).cross(db) / den;
    return a.p + da * t;
}

/// A command that changes the drawing without being one recorded
/// operation: it needs the lease.
std::unique_ptr<SimpleCommand> changing(std::unique_ptr<SimpleCommand> c)
{
    c->setChangesDrawing(true);
    return c;
}

void addDocumentCommands(Registry &r)
{
    r.addCommand(changing(std::make_unique<SimpleCommand>(
        "document.new", "Starts a new, empty drawing",
        schema({{"unit", kString}}), false,
        [](Session &s, const json &p) {
            s.resetDrawing();
            s.setFile(nullptr);
            s.document().clear();
            s.document().setUnit(p.value("unit", kDefaultUnit));
            s.solve();
            return json{{"unit", s.document().unit()}};
        })));
    r.addCommand(changing(std::make_unique<SimpleCommand>(
        "document.open",
        "Opens a drawing file; a file in use can be opened read-only",
        schema({{"path", kString}, {"readOnly", kBool}}, {"path"}),
        false, [](Session &s, const json &p) {
            auto file = DrawingFile::open(required(p, "path"),
                                          p.value("readOnly", false));
            json content = file->read();
            s.resetDrawing();
            documentFromJson(s.document(), content);
            s.setFile(std::move(file));
            s.solve();
            return json{{"path", s.file()->path()},
                        {"readOnly", s.file()->readOnly()},
                        {"features", s.document().features().size()}};
        })));
    r.addCommand(std::make_unique<SimpleCommand>(
        "document.save",
        "Saves the drawing; with a path, saves it as that file",
        schema({{"path", kString}, {"force", kBool}}), false,
        [](Session &s, const json &p) {
            if (p.contains("path")) {
                auto file = DrawingFile::create(p.at("path"));
                file->write(documentToJson(s.mainDocument()), true);
                s.setFile(std::move(file));
            } else {
                if (!s.file())
                    throw Error("no-file",
                                "the drawing has no file: give a path");
                s.file()->write(documentToJson(s.mainDocument()),
                                p.value("force", false));
            }
            return json{{"path", s.file()->path()}};
        }));
    r.addCommand(changing(std::make_unique<SimpleCommand>(
        "document.close", "Closes the drawing", schema(json::object()),
        false, [](Session &s, const json &) {
            s.resetDrawing();
            s.setFile(nullptr);
            s.document().clear();
            s.solve();
            return json::object();
        })));
    r.addCommand(std::make_unique<SimpleCommand>(
        "document.info", "Describes the drawing", schema(json::object()),
        false, [](Session &s, const json &) {
            json j = {{"unit", s.document().unit()},
                      {"features", s.document().features().size()},
                      {"canUndo", s.canUndo()},
                      {"canRedo", s.canRedo()},
                      {"version", s.version()},
                      {"solve", solveReportToJson(s.lastSolve())}};
            if (s.file()) {
                j["path"] = s.file()->path();
                j["readOnly"] = s.file()->readOnly();
            }
            return j;
        }));
    // @impl 0f87-6b19-659a-5e4b
    r.addCommand(std::make_unique<SimpleCommand>(
        "document.setUnit",
        "Sets the drawing's length unit; values are not converted",
        schema({{"unit", kString}}, {"unit"}), true,
        [](Session &s, const json &p) {
            s.document().setUnit(required(p, "unit"));
            return json{{"unit", s.document().unit()}};
        }));
}

void addEditCommands(Registry &r)
{
    r.addCommand(changing(std::make_unique<SimpleCommand>(
        "edit.undo", "Undoes the last operation", schema(json::object()),
        false, [](Session &s, const json &) {
            std::string label = s.undo();
            s.solve();
            return json{{"undone", label}};
        })));
    r.addCommand(changing(std::make_unique<SimpleCommand>(
        "edit.redo", "Redoes the last undone operation",
        schema(json::object()), false, [](Session &s, const json &) {
            std::string label = s.redo();
            s.solve();
            return json{{"redone", label}};
        })));
}

void addFeatureCommands(Registry &r)
{
    r.addCommand(std::make_unique<SimpleCommand>(
        "feature.create",
        "Creates a feature of any type: geometry, constraint, "
        "annotation or guide",
        schema({{"type", kString},
                {"name", kString},
                {"anonymous", kBool},
                {"construction", kBool},
                {"params", kAny},
                {"refs", {{"type", "array"}}},
                {"anchors", {{"type", "array"}}},
                {"props", {{"type", "object"}}},
                {"attributes",
                 {{"type", "array"},
                  {"description", "[{name, type, value}], as "
                                  "attribute.set takes them"}}},
                {"style", {{"type", "object"}}},
                {"layer", kString}},
               {"type"}),
        true, [](Session &s, const json &p) {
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
            auto kept = doc.typeOf(added).kept(added, Evaluator(doc));
            s.solve({}, preferred, {kept.begin(), kept.end()});
            json j = describe(s, doc.get(id));
            j["solve"] = solveSummary(s);
            return j;
        }));
    r.addCommand(std::make_unique<SimpleCommand>(
        "feature.get", "Describes a feature",
        schema({{"id", kString}}, {"id"}), false,
        [](Session &s, const json &p) {
            Id id = featureArg(s.document(), required(p, "id"));
            return describe(s, s.document().get(id));
        }));
    r.addCommand(std::make_unique<SimpleCommand>(
        "feature.list", "Lists the features, in creation order",
        schema({{"type", kString}, {"role", kString}}), false,
        [](Session &s, const json &p) {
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
        }));
    // @impl 0f87-6b19-dcd4-59e2
    // A drag: what is moved is held, the rest follows as far as the
    // constraints let it; an anonymous point moved stays anonymous.
    r.addCommand(std::make_unique<SimpleCommand>(
        "feature.move",
        "Moves features by [dx, dy]: points, the points a feature is "
        "built on, guides across; the rest of the drawing follows",
        schema({{"ids", {{"type", "array"}}},
                {"by", {{"type", "array"}}}},
               {"ids", "by"}),
        true, [](Session &s, const json &p) {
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
        }));

    // @impl 0f87-6b19-659a-5e4b
    // @impl 0f87-6b19-9bad-e2a3
    // The id selects the feature: it is never edited.
    r.addCommand(std::make_unique<SimpleCommand>(
        "feature.set",
        "Changes a feature's name, params, refs, props, flags or layer "
        "(within its tab); an anonymous point that is changed becomes a "
        "real point. The value of an annotation is what it measures and "
        "is not set. strict refuses a value that the other constraints do "
        "not allow, naming them, instead of keeping it unsatisfied",
        schema({{"id", kString},
                {"strict", kBool},
                {"name", kString},
                {"params", kAny},
                {"refs", {{"type", "array"}}},
                {"anchors", {{"type", "array"}}},
                {"props", {{"type", "object"}}},
                {"construction", kBool},
                {"active", kBool},
                {"hidden", kBool},
                {"layer", kString}},
               {"id"}),
        true, [](Session &s, const json &p) {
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
        }));
    r.addCommand(std::make_unique<SimpleCommand>(
        "feature.deleteCheck",
        "Lists the conflicts that deleting features would leave to "
        "resolve: the features depending on them",
        schema({{"ids", kStrings}}, {"ids"}), false,
        [](Session &s, const json &p) {
            const Document &doc = s.document();
            json conflicts;
            doc.deletionOf(idsArg(doc, p), conflicts);
            return json{{"conflicts", conflicts}};
        }));
    // @impl 0f87-6b1a-a49c-c727
    r.addCommand(std::make_unique<SimpleCommand>(
        "feature.hide",
        "Hides or shows features: a hidden one is drawn, and offered to a "
        "click, only in the hidden world. Without hidden, each one "
        "switches. The anonymous points they use follow: hidden when "
        "everything that uses them is",
        schema({{"ids", kStrings}, {"hidden", kBool}}, {"ids"}), true,
        [](Session &s, const json &p) {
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
        }));
    // @impl 0f87-6b19-659a-5e4b
    r.addCommand(std::make_unique<SimpleCommand>(
        "feature.delete",
        "Deletes features, resolving the features that depend on them "
        "(the conflicts of feature.deleteCheck): with cascade, they are "
        "deleted too; in resolve, each one by id gets {delete: true}, "
        "{refs: [...]} (all its new inputs) or {replace: {old: new}}. "
        "Unresolved conflicts fail the whole deletion, which then "
        "changes nothing",
        schema({{"ids", kStrings},
                {"cascade", kBool},
                {"resolve", {{"type", "object"}}}},
               {"ids"}),
        true, [](Session &s, const json &p) {
            Document &doc = s.document();
            return deleteFeatures(doc, idsArg(doc, p), p);
        }));
}

// @impl 0f87-6b1c-26e7-0de1
void addAttributeCommands(Registry &r)
{
    r.addCommand(std::make_unique<SimpleCommand>(
        "attribute.set",
        "Adds a custom attribute to a feature, or changes one: its type "
        "(integer, real, length, angle, boolean or text; needed to add "
        "one) and its value, a JSON value or a text as typed (\"12\", "
        "\"1.5 in\", \"30 deg\", \"yes\"). A type changed alone converts "
        "the value",
        schema({{"id", kString},
                {"name", kString},
                {"type", kString},
                {"value", kAny}},
               {"id", "name"}),
        true, [](Session &s, const json &p) {
            Document &doc = s.document();
            Feature f = doc.get(featureArg(doc, required(p, "id")));
            const std::string name = required(p, "name");
            if (name.empty())
                throw Error("bad-params", "an attribute has a name");
            auto it = std::find_if(
                f.attributes.begin(), f.attributes.end(),
                [&](const Attribute &a) { return a.name == name; });
            if (it == f.attributes.end()) {
                if (!p.contains("type"))
                    throw Error("bad-params", "a new attribute needs a "
                                              "type");
                std::string type = p["type"];
                f.attributes.push_back(
                    {name, type,
                     attributeValue(p.value("value", json()), type,
                                    doc.unit())});
            } else {
                std::string type = p.value("type", it->type);
                it->value = attributeValue(p.value("value", it->value),
                                           type, doc.unit());
                it->type = type;
            }
            doc.replace(f);
            return describe(s, doc.get(f.id));
        }));
    r.addCommand(std::make_unique<SimpleCommand>(
        "attribute.rename", "Renames a custom attribute of a feature",
        schema({{"id", kString}, {"name", kString}, {"to", kString}},
               {"id", "name", "to"}),
        true, [](Session &s, const json &p) {
            Document &doc = s.document();
            Feature f = doc.get(featureArg(doc, required(p, "id")));
            const std::string name = required(p, "name"),
                              to = required(p, "to");
            if (!f.attribute(name))
                throw Error("unknown-attribute",
                            f.name + " has no attribute " + name);
            if (to.empty())
                throw Error("bad-params", "an attribute has a name");
            if (to != name && f.attribute(to))
                throw Error("name-taken",
                            f.name + " already has an attribute " + to);
            for (Attribute &a : f.attributes)
                if (a.name == name)
                    a.name = to;
            doc.replace(f);
            return describe(s, doc.get(f.id));
        }));
    r.addCommand(std::make_unique<SimpleCommand>(
        "attribute.delete", "Deletes a custom attribute of a feature",
        schema({{"id", kString}, {"name", kString}}, {"id", "name"}), true,
        [](Session &s, const json &p) {
            Document &doc = s.document();
            Feature f = doc.get(featureArg(doc, required(p, "id")));
            const std::string name = required(p, "name");
            if (!f.attribute(name))
                throw Error("unknown-attribute",
                            f.name + " has no attribute " + name);
            std::erase_if(f.attributes, [&](const Attribute &a) {
                return a.name == name;
            });
            doc.replace(f);
            return describe(s, doc.get(f.id));
        }));
    // @impl 0f87-6b1c-26e7-7408
    r.addCommand(std::make_unique<SimpleCommand>(
        "feature.style",
        "Sets the graphics of geometry and guides: color (\"#rrggbb\"), "
        "line (solid, dash, dot, dash-dot, dash-dot-dot), width (screen "
        "pixels), point (cross, plus, dot, big-dot, circle, square) and "
        "size (screen pixels); a null resets one to the default",
        schema({{"ids", kStrings}, {"style", {{"type", "object"}}}},
               {"ids", "style"}),
        true, [](Session &s, const json &p) {
            Document &doc = s.document();
            const json &style = required(p, "style");
            std::vector<Feature> changed;
            for (Id id : idsArg(doc, p)) {
                Feature f = doc.get(id);
                f.style = styleArg(s, f, f.style, style);
                changed.push_back(std::move(f));
            }
            // All checked first: one bad feature changes none.
            json ids = json::array();
            for (Feature &f : changed) {
                ids.push_back(idToString(f.id));
                doc.replace(std::move(f));
            }
            return json{{"styled", ids}};
        }));
}

// @impl 0f87-6b1c-3f2d-be22
json libraryJson(const SymbolLibrary &l)
{
    json refused = json::array();
    for (const auto &[file, why] : l.refused)
        refused.push_back({{"file", file}, {"reason", why}});
    std::set<std::string> categories;
    for (const SymbolEntry &e : l.symbols)
        categories.insert(e.category);
    json j = {{"name", l.name},
              {"symbols", l.symbols.size()},
              {"categories", categories},
              {"refused", refused}};
    if (!l.path.empty())
        j["path"] = l.path;
    return j;
}

void addSymbolCommands(Registry &r)
{
    r.addCommand(std::make_unique<SimpleCommand>(
        "symbol.list",
        "Lists the symbols of the libraries, the default one first: key "
        "(library/category/name), library, category, name, title",
        schema({{"library", kString}, {"category", kString}}), false,
        [](Session &s, const json &p) {
            json list = json::array();
            for (const SymbolLibrary &l : s.symbolLibraries().all())
                for (const SymbolEntry &e : l.symbols) {
                    if (p.contains("library") && p["library"] != e.library)
                        continue;
                    if (p.contains("category") &&
                        p["category"] != e.category)
                        continue;
                    list.push_back({{"key", e.key},
                                    {"library", e.library},
                                    {"category", e.category},
                                    {"name", e.name},
                                    {"title", e.title}});
                }
            return list;
        }));
    r.addCommand(std::make_unique<SimpleCommand>(
        "symbol.get",
        "The SVG of a symbol: the drawing's own copy, else a library's",
        schema({{"key", kString}}, {"key"}), false,
        [](Session &s, const json &p) {
            const std::string key = required(p, "key");
            const std::string &svg = s.symbolSource(key);
            const SymbolEntry *e = s.symbolLibraries().find(key);
            return json{{"key", key},
                        {"title", e ? e->title : parseSymbol(svg).title},
                        {"svg", svg},
                        {"inDrawing",
                         s.document().symbols().count(key) > 0}};
        }));
    r.addCommand(std::make_unique<SimpleCommand>(
        "library.list", "Lists the symbol libraries, the default one first",
        schema(json::object()), false, [](Session &s, const json &) {
            json list = json::array();
            for (const SymbolLibrary &l : s.symbolLibraries().all())
                list.push_back(libraryJson(l));
            return list;
        }));
    r.addCommand(std::make_unique<SimpleCommand>(
        "library.add",
        "Adds a folder of SVG files as a symbol library, its subfolders "
        "the categories; named after the folder unless a name is given. "
        "The files that cannot be read are listed with why",
        schema({{"path", kString}, {"name", kString}}, {"path"}), false,
        [](Session &s, const json &p) {
            return libraryJson(s.symbolLibraries().add(
                required(p, "path"), p.value("name", std::string())));
        }));
    r.addCommand(std::make_unique<SimpleCommand>(
        "library.remove",
        "Removes an added symbol library; drawings keep their copies of "
        "its symbols",
        schema({{"name", kString}}, {"name"}), false,
        [](Session &s, const json &p) {
            s.symbolLibraries().remove(required(p, "name"));
            return json{{"removed", p["name"]}};
        }));
}

void addQueryCommands(Registry &r)
{
    // @impl 0f87-6b19-659a-0017
    r.addCommand(std::make_unique<SimpleCommand>(
        "vertex.eval",
        "Evaluates a vertex by its call: center, start or end of one "
        "feature, or intersect of two lines",
        schema({{"call", kString}, {"args", kStrings}},
               {"call", "args"}),
        false, [](Session &s, const json &p) {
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
        }));
    r.addCommand(std::make_unique<SimpleCommand>(
        "solver.solve", "Solves the constraints and reports the state",
        schema(json::object()), true, [](Session &s, const json &) {
            return solveReportToJson(s.solve());
        }));
    r.addCommand(std::make_unique<SimpleCommand>(
        "types.list", "Lists the feature types the plugins provide",
        schema(json::object()), false, [](Session &s, const json &) {
            json list = json::array();
            for (const FeatureType *t : s.registry().featureTypes())
                list.push_back({{"name", t->name()},
                                {"description", t->description()}});
            return list;
        }));
    r.addCommand(std::make_unique<SimpleCommand>(
        "tools.list",
        "Lists the tools the plugins provide: how a GUI makes features of "
        "their types from clicks, as constraint or annotation toolbar "
        "buttons",
        schema(json::object()), false, [](Session &s, const json &) {
            json list = json::array();
            for (const json &t : s.registry().tools())
                list.push_back(t);
            return list;
        }));
}

} // namespace

json leaseStatus(Session &s)
{
    json j = {{"client", s.currentClient()}, {"version", s.version()}};
    if (const auto &l = s.lease())
        j["lease"] = {{"client", l->client},
                      {"class", leaseClassName(l->kind)},
                      {"scope", leaseScopeName(l->scope)},
                      {"extensions", l->extensions},
                      {"mine", l->client == s.currentClient()}};
    else
        j["lease"] = nullptr;
    j["waiting"] = s.waiting();
    if (const Branch *b = s.branch())
        j["branch"] = {{"pending", b->pending.size()},
                       {"stale", s.stale(*b)}};
    return j;
}

// @impl 0f87-6b19-952a-7acb
void addLeaseCommands(Registry &r)
{
    r.addCommand(std::make_unique<SimpleCommand>(
        "lease.request",
        "Asks for the lease to change the drawing: first class works on "
        "the main branch, committing each change; servant works on its "
        "own branch until lease.commit. Granted at once if free, "
        "otherwise queued, first in, first out",
        schema({{"class", kString}, {"scope", kString}}), false,
        [](Session &s, const json &p) {
            bool granted = s.requestLease(
                leaseClassFromName(p.value("class", "first")),
                leaseScopeFromName(p.value("scope", "model")));
            json j = leaseStatus(s);
            j["granted"] = granted;
            return j;
        }));
    r.addCommand(std::make_unique<SimpleCommand>(
        "lease.extend",
        "Extends the lease; refused past the configured number of "
        "extensions while others wait",
        schema(json::object()), false, [](Session &s, const json &) {
            s.extendLease();
            return leaseStatus(s);
        }));
    r.addCommand(std::make_unique<SimpleCommand>(
        "lease.release",
        "Gives the lease up; uncommitted changes stay on the branch",
        schema(json::object()), false, [](Session &s, const json &) {
            s.releaseLease();
            return leaseStatus(s);
        }));
    r.addCommand(std::make_unique<SimpleCommand>(
        "lease.commit",
        "Commits the branch's changes to the main branch; refused when "
        "the main branch changed since the branch started",
        schema(json::object()), false, [](Session &s, const json &) {
            std::size_t n = s.commit();
            json j = leaseStatus(s);
            j["committed"] = n;
            return j;
        }));
    r.addCommand(std::make_unique<SimpleCommand>(
        "lease.discard", "Drops the branch's uncommitted changes",
        schema(json::object()), false, [](Session &s, const json &) {
            s.discard();
            return leaseStatus(s);
        }));
    r.addCommand(std::make_unique<SimpleCommand>(
        "lease.status",
        "Who holds the lease, who waits, and this client's branch",
        schema(json::object()), false,
        [](Session &s, const json &) { return leaseStatus(s); }));
}

// @impl 0f87-6b19-9fbe-07b0
/// Input quantization: the GUI asks the core where a shift-held input
/// lands, so that the snap rules live in one place. Nothing is kept.
void addInputCommands(Registry &r)
{
    r.addCommand(std::make_unique<SimpleCommand>(
        "input.setQuantization",
        "Sets the quantization of input: step, the base unit (a length, "
        "\"5 mm\" or in the drawing unit; 0 for one drawing unit), and "
        "angle, the base angle in degrees (45 by default)",
        schema({{"step", kAny}, {"angle", kAny}}), false,
        [](Session &s, const json &p) {
            Quantization &q = s.quantization();
            const std::string &unit = s.document().unit();
            if (p.contains("step")) {
                double step =
                    valueArg(p.at("step"), ValueKind::Length, unit);
                if (step < 0)
                    throw Error("bad-value", "the step is not negative");
                q.stepMm = step * unitInMm(unit);
            }
            if (p.contains("angle")) {
                double a = valueArg(p.at("angle"), ValueKind::Angle, unit);
                if (a <= 0 || a > 180)
                    throw Error("bad-value",
                                "the base angle is in (0, 180]");
                q.angle = a;
            }
            return json{{"step", q.stepMm > 0 ? q.stepMm / unitInMm(unit)
                                              : 1.0},
                        {"angle", q.angle}};
        }));
    r.addCommand(std::make_unique<SimpleCommand>(
        "input.candidates",
        "What a point input can be at a position, within tolerance (in "
        "the drawing unit): an existing point, a vertex, the crossing of "
        "two curves (0 degrees of freedom), a point on a curve (1), or a "
        "free point (2); fewest degrees of freedom first, then nearest. "
        "Each gives the input to pass on, and anchors to make a named "
        "point there. Also the features under the position, nearest "
        "first. Only what the view shows is offered: by default the shown "
        "world, visible layers and other tabs' geometry; hidden: the "
        "hidden world; allLayers: hidden layers too; otherTabs: false, "
        "the active tab only",
        schema({{"at", kAny},
                {"tolerance", kAny},
                {"hidden", kBool},
                {"allLayers", kBool},
                {"otherTabs", kBool}},
               {"at"}),
        false,
        [](Session &s, const json &p) {
            const Document &doc = s.document();
            const json &a = required(p, "at");
            if (!a.is_array() || a.size() != 2)
                throw Error("bad-params", "a position is [x, y]");
            Vec2 at{valueArg(a[0], ValueKind::Length, doc.unit()),
                    valueArg(a[1], ValueKind::Length, doc.unit())};
            double tol = p.contains("tolerance")
                             ? valueArg(p.at("tolerance"), ValueKind::Length,
                                        doc.unit())
                             : 0.0;
            Showing showing;
            showing.hidden = p.value("hidden", false);
            showing.allLayers = p.value("allLayers", false);
            showing.otherTabs = p.value("otherTabs", true);
            return inputCandidates(doc, at, tol, showing);
        }));
    r.addCommand(std::make_unique<SimpleCommand>(
        "input.snap",
        "Where a quantized input lands: at rounded to the grid of the "
        "base unit; or, from a previous point, along the nearest multiple "
        "of the base angle at a rounded length or where it crosses a grid "
        "line, or at a grid point, whichever is nearest (along tells which); "
        "with on, a curve: where that direction meets it (on: true), else "
        "as without",
        schema({{"at", kAny}, {"from", kAny}, {"on", kAny}}, {"at"}), false,
        [](Session &s, const json &p) {
            const Quantization &q = s.quantization();
            const std::string &unit = s.document().unit();
            double step = q.stepMm > 0 ? q.stepMm / unitInMm(unit) : 1.0;
            auto position = [&](const json &a) {
                if (!a.is_array() || a.size() != 2)
                    throw Error("bad-params", "a position is [x, y]");
                return Vec2{valueArg(a[0], ValueKind::Length, unit),
                            valueArg(a[1], ValueKind::Length, unit)};
            };
            auto round = [&](double v) {
                return std::round(v / step) * step;
            };
            Vec2 at = position(required(p, "at"));
            if (!p.contains("from"))
                return json{{"at", {round(at.x), round(at.y)}}};
            Vec2 from = position(p.at("from")), d = at - from;
            double deg = toDegrees(std::atan2(d.y, d.x));
            double snapped = std::round(deg / q.angle) * q.angle;
            Vec2 u{std::cos(toRadians(snapped)),
                   std::sin(toRadians(snapped))};
            // @impl 0f87-6b1f-f1df-5886
            // Kept along that direction, onto the curve under the mouse.
            if (p.contains("on"))
                if (auto hit = rayOnCurve(s.document(),
                                          refArg(s.document(), p.at("on")),
                                          from, u, at))
                    return json{{"at", {hit->x, hit->y}},
                                {"angle", std::fmod(snapped + 360, 360)},
                                {"length", (*hit - from).norm()},
                                {"on", true}};
            // @impl 0f87-6b1f-f1df-5886
            // Whichever is nearest the mouse: along that direction at a
            // rounded length or where it crosses a grid line, or a grid
            // point; the direction kept when as near.
            std::vector<Vec2> along{from + u * std::max(0.0, round(d.dot(u)))};
            Vec2 foot = from + u * std::max(0.0, d.dot(u));
            for (int axis : {0, 1}) {
                double ua = axis == 0 ? u.x : u.y;
                if (std::abs(ua) < 1e-9)
                    continue;
                double f = axis == 0 ? from.x : from.y;
                double g = round(axis == 0 ? foot.x : foot.y);
                for (double line : {g - step, g, g + step}) {
                    double t = (line - f) / ua;
                    if (t > 1e-9)
                        along.push_back(from + u * t);
                }
            }
            Vec2 end = along.front();
            for (Vec2 c : along)
                if ((c - at).norm() < (end - at).norm() - 1e-9)
                    end = c;
            Vec2 grid{round(at.x), round(at.y)};
            if ((grid - at).norm() < (end - at).norm() - 1e-9)
                return json{{"at", {grid.x, grid.y}}, {"along", false}};
            return json{{"at", {end.x, end.y}},
                        {"angle", std::fmod(snapped + 360, 360)},
                        {"length", (end - from).norm()},
                        {"along", true}};
        }));
}

// @impl 0f87-6b19-993d-5d2a
void addScriptCommands(Registry &r)
{
    r.addCommand(std::make_unique<SimpleCommand>(
        "script.run",
        "Runs a Lua script, sandboxed, as one undoable change: dp.<group>."
        "<command>{params} or dp.call(name, params) runs a command; a "
        "failing script changes nothing",
        schema({{"code", kString}, {"name", kString}}, {"code"}), true,
        [](Session &s, const json &p) {
            return ScriptEngine(s).run(required(p, "code"),
                                       p.value("name", "script"));
        }));
    r.addCommand(std::make_unique<SimpleCommand>(
        "script.query",
        "Runs a Lua script that only reads the drawing; no lease needed",
        schema({{"code", kString}, {"name", kString}}, {"code"}), false,
        [](Session &s, const json &p) {
            struct ReadOnly {
                Session &s;
                ~ReadOnly() { s.setReadOnly(false); }
            } guard{s};
            s.setReadOnly(true);
            return ScriptEngine(s).run(required(p, "code"),
                                       p.value("name", "query"));
        }));
    r.addCommand(std::make_unique<SimpleCommand>(
        "macro.start",
        "Starts recording this client's changes as a Lua macro",
        schema(json::object()), false, [](Session &s, const json &) {
            s.startMacro();
            return json::object();
        }));
    // @impl 0f87-6b29-60dd-3a93
    r.addCommand(std::make_unique<SimpleCommand>(
        "macro.status",
        "Whether this client's changes are being recorded, and the macro "
        "so far, empty when nothing is recorded yet",
        schema(json::object()), false, [](Session &s, const json &) {
            const MacroRecorder *m = s.macro();
            return json{{"recording", m != nullptr},
                        {"script", m ? m->script() : std::string()}};
        }));
    r.addCommand(std::make_unique<SimpleCommand>(
        "macro.stop",
        "Stops recording and returns the macro, a Lua script that "
        "script.run replays",
        schema(json::object()), false, [](Session &s, const json &) {
            return json{{"script", s.stopMacro()}};
        }));
}

void registerCoreCommands(Registry &registry)
{
    addScriptCommands(registry);
    addInputCommands(registry);
    addLeaseCommands(registry);
    addDocumentCommands(registry);
    addEditCommands(registry);
    addFeatureCommands(registry);
    addAttributeCommands(registry);
    addSymbolCommands(registry);
    addQueryCommands(registry);
    addTabCommands(registry);
}

} // namespace dp
