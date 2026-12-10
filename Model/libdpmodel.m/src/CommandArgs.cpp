#include <dp/CommandArgs.h>
#include <dp/Command.h>
#include <dp/Document.h>
#include <dp/Error.h>
#include <dp/Evaluator.h>
#include <dp/FeatureType.h>
#include <dp/Geometry.h>

#include <algorithm>
#include <map>
#include <optional>

namespace dp {

SimpleCommand::SimpleCommand(std::string name, std::string description,
                             nlohmann::json schema, bool modifies,
                             Function function)
    : name_(std::move(name)), description_(std::move(description)),
      schema_(std::move(schema)), modifies_(modifies), changes_(modifies),
      function_(std::move(function))
{
}

bool SimpleCommand::changesDrawing() const { return changes_; }

SimpleCommand &SimpleCommand::setChangesDrawing(bool changes)
{
    changes_ = changes;
    return *this;
}

std::string SimpleCommand::name() const { return name_; }

std::string SimpleCommand::description() const { return description_; }

nlohmann::json SimpleCommand::inputSchema() const { return schema_; }

bool SimpleCommand::modifiesModel() const { return modifies_; }

nlohmann::json SimpleCommand::run(Session &session,
                                  const nlohmann::json &params) const
{
    return function_(session, params);
}

Id featureArg(const Document &doc, const nlohmann::json &arg)
{
    if (!arg.is_string())
        throw Error("bad-params", "a feature is given by id or name, "
                                  "not " + arg.dump());
    std::string s = arg.get<std::string>();
    if (const Feature *f = doc.findByName(s))
        return f->id;
    if (!s.empty() && s.find_first_not_of("0123456789") ==
                          std::string::npos) {
        Id id = idFromString(s);
        doc.get(id);
        return id;
    }
    throw Error("unknown-feature", "no feature '" + s + "'");
}

// @impl 0f87-6b19-659a-0017
Ref refArg(const Document &doc, const nlohmann::json &arg)
{
    if (arg.is_string()) {
        std::string s = arg.get<std::string>();
        auto open = s.find('(');
        if (open != std::string::npos && s.back() == ')') {
            std::string vertex = s.substr(0, open);
            std::string target = s.substr(open + 1,
                                          s.size() - open - 2);
            return Ref{featureArg(doc, target), vertex};
        }
        return Ref{featureArg(doc, arg), {}};
    }
    if (arg.is_object()) {
        if (arg.contains("frame"))
            return refFromJson(arg);
        if (arg.contains("feature"))
            return Ref{featureArg(doc, arg.at("feature")),
                       arg.value("vertex", std::string())};
    }
    throw Error("bad-ref", "not a reference: " + arg.dump());
}

namespace {

bool sameAnchors(const std::vector<Ref> &a, const std::vector<Ref> &b)
{
    if (a.size() != b.size())
        return false;
    for (const Ref &r : a)
        if (std::find(b.begin(), b.end(), r) == b.end())
            return false;
    return true;
}

/// The anonymous point kept on exactly these anchors, or a new one at p.
Ref anchoredPoint(Document &doc, std::vector<Ref> anchors, Vec2 p,
                  bool share)
{
    if (share)
        for (const auto &[id, f] : doc.features())
            if (f.anonymous && f.type == "point" && f.refs.empty() &&
                sameAnchors(f.anchors, anchors))
                return Ref{id, {}};
    Feature f;
    f.type = "point";
    f.anonymous = true;
    f.params = {p.x, p.y};
    f.anchors = std::move(anchors);
    return Ref{doc.add(std::move(f)), {}};
}

Vec2 positionArg(const Document &doc, const nlohmann::json &arg)
{
    if (!arg.is_array() || arg.size() != 2)
        throw Error("bad-params", "a position is [x, y]");
    return {valueArg(arg[0], ValueKind::Length, doc.unit()),
            valueArg(arg[1], ValueKind::Length, doc.unit())};
}

Vec2 nearestOn(const Evaluator &ev, const Ref &curve, Vec2 p)
{
    Shape s = ev.shape(curve);
    if (s == Shape::Line) {
        Line l = ev.line(curve);
        Vec2 d = l.q - l.p;
        double dd = d.dot(d);
        return dd < 1e-24 ? l.p : l.p + d * ((p - l.p).dot(d) / dd);
    }
    if (s == Shape::Circle) {
        Circle c = ev.circle(curve);
        Vec2 v = p - c.center;
        double n = v.norm();
        return n < 1e-12 ? c.center + Vec2{c.radius, 0}
                         : c.center + v * (c.radius / n);
    }
    throw Error("bad-ref", "a point is put on a line or a curve");
}

Ref crossing(Document &doc, const Ref &a, const Ref &b,
             const nlohmann::json *at)
{
    Evaluator ev(doc);
    for (const Ref &r : {a, b}) {
        Shape s = ev.shape(r);
        if (s != Shape::Line && s != Shape::Circle)
            throw Error("bad-ref", "only curves intersect");
    }
    Vec2 p;
    if (at) {
        p = positionArg(doc, *at);
    } else if (ev.shape(a) == Shape::Line && ev.shape(b) == Shape::Line) {
        Line la = ev.line(a), lb = ev.line(b);
        Vec2 da = la.q - la.p, db = lb.q - lb.p;
        double den = da.cross(db);
        if (std::abs(den) < 1e-12 * std::max(1.0, da.norm() * db.norm()))
            throw Error("no-intersection", "the lines are parallel");
        p = la.p + da * ((lb.p - la.p).cross(db) / den);
    } else {
        throw Error("bad-params", "give at to pick the crossing of "
                                  "curves");
    }
    return anchoredPoint(doc, {a, b}, p, true);
}

} // namespace

// @impl 0f87-6b19-79bc-8614
Ref pointInput(Document &doc, const nlohmann::json &arg)
{
    if (arg.is_array())
        return anchoredPoint(doc, {}, positionArg(doc, arg), false);
    if (arg.is_object() && arg.contains("on")) {
        Ref curve = refArg(doc, arg.at("on"));
        Vec2 p = nearestOn(Evaluator(doc), curve,
                           positionArg(doc, required(arg, "at")));
        return anchoredPoint(doc, {curve}, p, false);
    }
    if (arg.is_object() && arg.contains("intersect")) {
        const nlohmann::json &two = arg.at("intersect");
        if (!two.is_array() || two.size() != 2)
            throw Error("bad-params", "intersect takes two curves");
        return crossing(doc, refArg(doc, two[0]), refArg(doc, two[1]),
                        arg.contains("at") ? &arg.at("at") : nullptr);
    }
    if (arg.is_string()) {
        std::string s = arg.get<std::string>();
        const std::string call = "intersect(";
        auto comma = s.find(',');
        if (s.rfind(call, 0) == 0 && s.back() == ')' &&
            comma != std::string::npos) {
            auto trim = [](std::string t) {
                t.erase(0, t.find_first_not_of(' '));
                t.erase(t.find_last_not_of(' ') + 1);
                return t;
            };
            std::string a = trim(s.substr(call.size(),
                                          comma - call.size()));
            std::string b = trim(s.substr(comma + 1,
                                          s.size() - comma - 2));
            return crossing(doc, refArg(doc, a), refArg(doc, b), nullptr);
        }
    }
    Ref r = refArg(doc, arg);
    while (r.id != 0 && !r.vertex.empty()) {
        const Feature &f = doc.get(r.id);
        std::optional<Ref> input = doc.typeOf(f).vertexPoint(f, r.vertex);
        if (!input) {
            Vec2 p = Evaluator(doc).point(r);
            return anchoredPoint(doc, {r}, p, true);
        }
        r = *input;
    }
    return r;
}

std::vector<Ref> inputsArg(Document &doc, const nlohmann::json &arg)
{
    if (!arg.is_array())
        throw Error("bad-params", "refs are an array");
    std::vector<Ref> refs;
    for (const nlohmann::json &r : arg)
        refs.push_back(pointInput(doc, r));
    return refs;
}

double valueArg(const nlohmann::json &arg, ValueKind kind,
                const std::string &drawingUnit)
{
    if (arg.is_number())
        return arg.get<double>();
    if (arg.is_string())
        return parseValue(arg.get<std::string>(), kind, drawingUnit);
    throw Error("bad-value", "not a value: " + arg.dump());
}

const nlohmann::json &required(const nlohmann::json &params,
                               const char *key)
{
    if (!params.contains(key))
        throw Error("bad-params",
                    std::string("missing parameter '") + key + "'");
    return params.at(key);
}

namespace {

using json = nlohmann::json;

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

} // namespace

// @impl 0f87-6b19-9bac-eb49
json deleteFeatures(Document &doc, std::set<Id> ids, const json &p)
{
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
}

// @impl 0f87-6b19-f781-c154
/// A tab given by identifier or name.
Id tabArg(const Document &doc, const nlohmann::json &arg)
{
    if (!arg.is_string())
        throw Error("bad-params", "a tab is its id or its name");
    const std::string text = arg.get<std::string>();
    for (const Tab &t : doc.tabs())
        if (t.name == text || idToString(t.id) == text)
            return t.id;
    throw Error("unknown-tab", "no tab " + text);
}

/// A layer given by identifier, or by name: in the active tab first.
Id layerArg(const Document &doc, const nlohmann::json &arg)
{
    if (!arg.is_string())
        throw Error("bad-params", "a layer is its id or its name");
    const std::string text = arg.get<std::string>();
    for (const Tab &t : doc.tabs())
        for (const Layer &l : t.layers)
            if (idToString(l.id) == text)
                return l.id;
    if (const Tab *t = doc.findTab(doc.activeTab()))
        for (const Layer &l : t->layers)
            if (l.name == text)
                return l.id;
    for (const Tab &t : doc.tabs())
        for (const Layer &l : t.layers)
            if (l.name == text)
                return l.id;
    throw Error("unknown-layer", "no layer " + text);
}

} // namespace dp
