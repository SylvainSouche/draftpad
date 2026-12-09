// The core's own commands. Feature types, and the commands specific to
// them, come from plugins; these act on any feature.
#include "Candidates.h"

#include <dp/CommandArgs.h>
#include <dp/Document.h>
#include <dp/Error.h>
#include <dp/Evaluator.h>
#include <dp/Registry.h>
#include <dp/Serializer.h>
#include <dp/Script.h>
#include <dp/Session.h>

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

json describe(const Session &s, const Feature &f)
{
    const Document &doc = s.document();
    const FeatureType &t = doc.typeOf(f);
    json j = featureToJson(f);
    j["role"] = roleName(t.role(f));
    json names = json::array();
    for (const ParamSpec &p : t.params(f))
        names.push_back(p.name);
    j["paramNames"] = names;
    auto st = s.lastSolve().states.find(f.id);
    if (st != s.lastSolve().states.end())
        j["state"] = dofStateName(st->second);
    Evaluator ev(doc);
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
    } catch (const Error &) {
        // degenerate geometry: nothing to measure
    }
    return j;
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

// @impl 0f87-6b19-9bac-eb49
/// What to do with one dependent of a deletion.
struct Resolution {
    bool remove = false;
    std::optional<json> refs;    ///< Its new inputs, all of them.
    std::optional<json> replace; ///< Or, {old input: new input}.
    bool applied = false;
};

/// Gives a dependent new inputs, so that it no longer uses what is
/// deleted. A part made by an operation whose new inputs no longer start
/// with that operation becomes an ordinary feature.
void reassign(Document &doc, Id id, Resolution &r)
{
    Feature f = doc.get(id);
    if (r.refs) {
        f.refs = inputsArg(doc, *r.refs);
    } else {
        if (!r.replace->is_object())
            throw Error("bad-params", "replace is {old input: new input}");
        for (const auto &[from, to] : r.replace->items()) {
            Id old = featureArg(doc, json(from));
            bool found = false;
            for (Ref &ref : f.refs)
                if (ref.id == old) {
                    ref = pointInput(doc, to);
                    found = true;
                }
            if (!found)
                throw Error("bad-params", f.name + " does not use " + from);
        }
    }
    if (f.props.value("operation", false) &&
        (f.refs.empty() || f.refs[0].id == 0 ||
         doc.get(f.refs[0].id).type != "cut"))
        f.props.erase("operation");
    doc.typeOf(f).complete(f, Evaluator(doc));
    doc.replace(f);
    r.applied = true;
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
                {"props", {{"type", "object"}}}},
               {"type"}),
        true, [](Session &s, const json &p) {
            Document &doc = s.document();
            Feature f;
            f.type = required(p, "type").get<std::string>();
            doc.typeOf(f);
            f.name = p.value("name", std::string());
            f.anonymous = p.value("anonymous", false);
            f.construction = p.value("construction", false);
            if (p.contains("refs"))
                f.refs = inputsArg(doc, p.at("refs"));
            if (p.contains("anchors"))
                f.anchors = refsArg(doc, p.at("anchors"));
            if (p.contains("props"))
                f.props = propsArg(doc, f, p.at("props"));
            f.params = paramsArg(doc, f, p.value("params", json()));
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
            json list = json::array();
            for (const auto &[id, f] : doc.features()) {
                if (p.contains("type") && p.at("type") != f.type)
                    continue;
                const char *role = roleName(doc.typeOf(f).role(f));
                if (p.contains("role") && p.at("role") != role)
                    continue;
                list.push_back(describe(s, f));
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
            for (const json &arg : required(p, "ids")) {
                const Feature &f = doc.get(featureArg(doc, arg));
                if (f.type == "point") {
                    movePoint(f.id);
                } else if (f.type == "guide") {
                    if (!moved.insert(f.id).second)
                        continue;
                    Feature g = f;
                    g.params[0] += g.props.value("orientation", "") ==
                                           "vertical"
                                       ? dx
                                       : dy;
                    doc.replace(g);
                } else {
                    for (const Ref &r : f.refs)
                        if (r.vertex.empty() && r.id != 0)
                            if (const Feature *q = doc.find(r.id);
                                q && q->type == "point")
                                movePoint(q->id);
                    moved.insert(f.id);
                }
            }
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
        "Changes a feature's name, params, refs, props or flags; an "
        "anonymous point that is changed becomes a real point",
        schema({{"id", kString},
                {"name", kString},
                {"params", kAny},
                {"refs", {{"type", "array"}}},
                {"anchors", {{"type", "array"}}},
                {"props", {{"type", "object"}}},
                {"construction", kBool},
                {"active", kBool}},
               {"id"}),
        true, [](Session &s, const json &p) {
            Document &doc = s.document();
            Feature f = doc.get(featureArg(doc, required(p, "id")));
            bool changed = false;
            if (p.contains("refs")) {
                f.refs = inputsArg(doc, p.at("refs"));
                changed = true;
            }
            if (p.contains("anchors")) {
                f.anchors = refsArg(doc, p.at("anchors"));
                changed = true;
            }
            if (p.contains("props")) {
                f.props = propsArg(doc, f, p.at("props"));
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
            // @impl 0f87-6b19-659a-5e4b
            // The rest follows what was edited, and an edited constraint
            // keeps what it does not measure.
            auto kept = doc.typeOf(f).kept(f, Evaluator(doc));
            s.solve({f.id}, {}, {kept.begin(), kept.end()});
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
            // @impl 0f87-6b19-9bac-eb49
            Document &doc = s.document();
            std::set<Id> ids = idsArg(doc, p);
            bool cascade = p.value("cascade", false);
            std::map<Id, Resolution> plan;
            const json resolve = p.value("resolve", json::object());
            for (const auto &[key, how] : resolve.items()) {
                Resolution r;
                r.remove = how.value("delete", false);
                if (how.contains("refs"))
                    r.refs = how.at("refs");
                if (how.contains("replace"))
                    r.replace = how.at("replace");
                if (!r.remove && !r.refs && !r.replace)
                    throw Error("bad-params", "resolve " + key +
                                                  " with delete, refs or "
                                                  "replace");
                plan[featureArg(doc, json(key))] = r;
            }
            json reassigned = json::array();
            for (;;) {
                json conflicts;
                ids = doc.deletionOf(ids, conflicts);
                if (conflicts.empty())
                    break;
                bool progress = false;
                json open = json::array();
                for (const json &c : conflicts) {
                    Id d = idFromString(c["id"]);
                    if (ids.count(d))
                        continue;
                    auto it = plan.find(d);
                    if (cascade || (it != plan.end() && it->second.remove)) {
                        ids.insert(d);
                        progress = true;
                    } else if (it != plan.end() && !it->second.applied) {
                        reassign(doc, d, it->second);
                        reassigned.push_back(idToString(d));
                        progress = true;
                    } else {
                        open.push_back(c);
                    }
                }
                if (!progress)
                    throw Error("has-dependents",
                                "other features depend on what is "
                                "deleted: resolve each of them",
                                open);
            }
            doc.remove(ids);
            json deleted = json::array();
            for (Id id : ids)
                deleted.push_back(idToString(id));
            return json{{"deleted", deleted}, {"reassigned", reassigned}};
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
        "point there. Also the features under the position, nearest first",
        schema({{"at", kAny}, {"tolerance", kAny}}, {"at"}), false,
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
            return inputCandidates(doc, at, tol);
        }));
    r.addCommand(std::make_unique<SimpleCommand>(
        "input.snap",
        "Where a quantized input lands: at rounded to the grid of the "
        "base unit; or, from a previous point, along the nearest multiple "
        "of the base angle, its length rounded to the base unit",
        schema({{"at", kAny}, {"from", kAny}}, {"at"}), false,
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
            double length = std::max(0.0, round(d.dot(u)));
            Vec2 end = from + u * length;
            return json{{"at", {end.x, end.y}},
                        {"angle", std::fmod(snapped + 360, 360)},
                        {"length", length}};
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
    addQueryCommands(registry);
}

} // namespace dp
