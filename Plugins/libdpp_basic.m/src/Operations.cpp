// Geometric operations and copying: split, cut, relimit, symmetry,
// duplicate, and copy, cut and paste.
#include "Basic.h"

#include <dp/CommandArgs.h>
#include <dp/Document.h>
#include <dp/Schema.h>
#include <dp/Session.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <set>

namespace dp::basic {

namespace arg = schema;

namespace {

using json = nlohmann::json;

Vec2 pointArg(const Document &doc, const json &arg)
{
    if (!arg.is_array() || arg.size() != 2)
        throw Error("bad-params", "a location is [x, y]");
    return {valueArg(arg[0], ValueKind::Length, doc.unit()),
            valueArg(arg[1], ValueKind::Length, doc.unit())};
}

std::set<Id> idsArg(const Document &doc, const json &params)
{
    const json &arg = required(params, "ids");
    if (!arg.is_array())
        throw Error("bad-params", "ids are an array");
    std::set<Id> ids;
    for (const json &i : arg)
        ids.insert(featureArg(doc, i));
    return ids;
}

json idList(const Document &doc, const std::vector<Id> &ids)
{
    json list = json::array();
    for (Id id : ids) {
        const Feature &f = doc.get(id);
        list.push_back({{"id", idToString(id)}, {"name", f.name},
                        {"type", f.type}});
    }
    return list;
}

double scaleOf(const Line &l) { return std::max(1.0, (l.q - l.p).norm()); }

/// The intersections of two lines, as parameters t along the first.
/// A segment is only crossed between its ends.
std::vector<double> crossLines(const Line &a, const Line &b)
{
    Vec2 da = a.q - a.p, db = b.q - b.p;
    double den = da.cross(db);
    if (std::abs(den) < 1e-12)
        return {};
    double t = (b.p - a.p).cross(db) / den;
    double u = (b.p - a.p).cross(da) / den;
    if (!b.infinite && (u < -1e-9 || u > 1 + 1e-9))
        return {};
    return {t};
}

/// The intersections of a line and a circle, as parameters along it.
std::vector<double> crossLineCircle(const Line &l, const Circle &c)
{
    Vec2 d = l.q - l.p, f = l.p - c.center;
    double a = d.dot(d), b = 2 * f.dot(d);
    double k = f.dot(f) - c.radius * c.radius;
    double disc = b * b - 4 * a * k;
    if (a < 1e-24 || disc < -1e-12 * a)
        return {};
    double r = std::sqrt(std::max(0.0, disc));
    if (r < 1e-12)
        return {-b / (2 * a)};
    return {(-b - r) / (2 * a), (-b + r) / (2 * a)};
}

/// The intersections of two circles, as points.
std::vector<Vec2> crossCircles(const Circle &a, const Circle &b)
{
    Vec2 d = b.center - a.center;
    double dist = d.norm();
    if (dist < 1e-12 || dist > a.radius + b.radius + 1e-9 ||
        dist < std::abs(a.radius - b.radius) - 1e-9)
        return {};
    double x = (dist * dist + a.radius * a.radius - b.radius * b.radius) /
               (2 * dist);
    double h = std::sqrt(std::max(0.0, a.radius * a.radius - x * x));
    Vec2 u = d * (1 / dist), n{-u.y, u.x};
    Vec2 m = a.center + u * x;
    if (h < 1e-12)
        return {m};
    return {m + n * h, m - n * h};
}

double angleOn(const Circle &c, Vec2 p)
{
    double deg = toDegrees(std::atan2(p.y - c.center.y, p.x - c.center.x));
    return deg < 0 ? deg + 360 : deg;
}

/// One place where a feature is cut.
struct Location {
    double key;               ///< t along a line, degrees on a circle.
    Vec2 position;            ///< Where it is.
    std::optional<Ref> point; ///< An existing point there, if any.
    std::vector<Ref> anchors; ///< What a new point there is anchored to.
};

/// What a cut, split or relimit asks for.
struct CutRequest {
    Id source = 0;
    std::optional<Ref> cutter;
    std::vector<Vec2> at;
    std::optional<Vec2> keep;
    std::string kind;
};

std::vector<Location> locate(const Document &doc, const CutRequest &rq)
{
    Evaluator ev(doc);
    Ref src{rq.source, {}};
    Shape shape = ev.shape(src);
    std::vector<Location> locs;
    auto onLine = [&](const Line &l, double t, std::vector<Ref> anchors,
                      std::optional<Ref> point = std::nullopt) {
        locs.push_back({t, l.p + (l.q - l.p) * t, point,
                        std::move(anchors)});
    };
    if (shape == Shape::Line) {
        Line l = ev.line(src);
        if (l.infinite)
            throw Error("unsupported", "an infinite line is not cut");
        Vec2 d = l.q - l.p;
        for (Vec2 p : rq.at)
            onLine(l, (p - l.p).dot(d) / d.dot(d), {src});
        if (rq.cutter) {
            Shape cs = ev.shape(*rq.cutter);
            if (cs == Shape::Point) {
                Vec2 p = ev.point(*rq.cutter);
                if (std::abs(signedDistance(p, l)) > 1e-6 * scaleOf(l))
                    throw Error("cutter-not-on-feature",
                                "the cutting point is not on the line");
                onLine(l, (p - l.p).dot(d) / d.dot(d), {}, *rq.cutter);
            } else if (cs == Shape::Line) {
                for (double t : crossLines(l, ev.line(*rq.cutter)))
                    onLine(l, t, {src, *rq.cutter});
            } else {
                for (double t :
                     crossLineCircle(l, ev.circle(*rq.cutter)))
                    onLine(l, t, {src, *rq.cutter});
            }
        }
        std::erase_if(locs, [](const Location &x) {
            return x.key <= 1e-9 || x.key >= 1 - 1e-9;
        });
    } else if (shape == Shape::Circle) {
        Circle c = ev.circle(src);
        auto onCircle = [&](Vec2 p, std::vector<Ref> anchors,
                            std::optional<Ref> point = std::nullopt) {
            double a = angleOn(c, p);
            locs.push_back({a, pointAt(c, a), point, std::move(anchors)});
        };
        for (Vec2 p : rq.at)
            onCircle(p, {src});
        if (rq.cutter) {
            Shape cs = ev.shape(*rq.cutter);
            if (cs == Shape::Point) {
                Vec2 p = ev.point(*rq.cutter);
                if (std::abs((p - c.center).norm() - c.radius) >
                    1e-6 * std::max(1.0, c.radius))
                    throw Error("cutter-not-on-feature",
                                "the cutting point is not on the circle");
                onCircle(p, {}, *rq.cutter);
            } else if (cs == Shape::Line) {
                Line l = ev.line(*rq.cutter);
                for (double t : crossLineCircle(l, c))
                    if (l.infinite || (t >= -1e-9 && t <= 1 + 1e-9))
                        onCircle(l.p + (l.q - l.p) * t,
                                 {src, *rq.cutter});
            } else {
                for (Vec2 p : crossCircles(c, ev.circle(*rq.cutter)))
                    onCircle(p, {src, *rq.cutter});
            }
        }
        // @impl 0f87-6b19-a22d-28df
        // On an arc, a cut is placed by its angle from the start, and
        // only cuts strictly inside the arc count.
        if (c.arc) {
            double sweep = c.end - c.start;
            for (Location &x : locs)
                x.key = std::fmod(x.key - c.start + 720, 360);
            std::erase_if(locs, [&](const Location &x) {
                return x.key <= 1e-9 || x.key >= sweep - 1e-9;
            });
        }
    } else {
        throw Error("unsupported", "only lines and circles are cut");
    }
    std::sort(locs.begin(), locs.end(),
              [](const Location &a, const Location &b) {
                  return a.key < b.key;
              });
    // Two cuts at one place are one.
    auto same = [&](const Location &a, const Location &b) {
        return (a.position - b.position).norm() < 1e-9;
    };
    locs.erase(std::unique(locs.begin(), locs.end(), same), locs.end());
    if (locs.empty())
        throw Error("no-intersection", "nothing cuts the feature");
    if (shape == Shape::Circle && !ev.circle(src).arc && locs.size() < 2)
        throw Error("needs-two-cuts", "a circle is cut in two places at "
                                      "least");
    return locs;
}

/// The distance from a point to a segment.
double toSegment(Vec2 p, Vec2 a, Vec2 b)
{
    Vec2 d = b - a;
    double t = std::clamp((p - a).dot(d) / std::max(d.dot(d), 1e-24), 0.0,
                          1.0);
    return (p - (a + d * t)).norm();
}

// @impl 0f87-6b19-72c5-40cd
/// Cuts a line, a circle or an arc into parts that replace it. A place
/// is a location's index, -1 for the start and the number of locations
/// for the end; a part goes from one to another.
class Cut {
public:
    Cut(Document &doc, const CutRequest &rq);
    json run();

private:
    using Part = std::pair<long, long>;

    std::vector<Part> divide() const;
    Vec2 position(long place) const;
    double angle(long place) const;
    double distance(const Part &part, Vec2 p) const;
    std::size_t nearestPart(const std::vector<Part> &parts, Vec2 p) const;
    void addRecord();
    Ref point(long place);
    Id addPart(const Part &part, std::size_t number);

    long count() const { return long(locs_.size()); }

    Document &doc_;
    Evaluator ev_;
    const CutRequest &rq_;
    Feature source_;
    std::optional<Circle> circle_; ///< The source's, unless a line.
    bool arc_;
    std::vector<Location> locs_;
    std::vector<Ref> ends_; ///< The source's own end points.
    Ref record_;
    std::map<long, Ref> points_; ///< Shared by the parts on either side.
};

Cut::Cut(Document &doc, const CutRequest &rq)
    : doc_(doc), ev_(doc), rq_(rq), source_(doc.get(rq.source))
{
    const Ref src{rq.source, {}};
    if (ev_.shape(src) == Shape::Circle)
        circle_ = ev_.circle(src);
    arc_ = circle_ && circle_->arc;
    locs_ = locate(doc, rq);
    ends_ = inputs(source_);
    if (!arc_)
        return;
    // An arc's end that is no point of its own gets the anonymous point
    // kept there.
    const std::string id = idToString(rq.source);
    ends_ = {pointInput(doc, {{"feature", id}, {"vertex", "start"}}),
             pointInput(doc, {{"feature", id}, {"vertex", "end"}})};
}

std::vector<Cut::Part> Cut::divide() const
{
    std::vector<Part> parts;
    if (circle_ && !arc_) {
        for (long i = 0; i < count(); ++i)
            parts.push_back({i, (i + 1) % count()});
        return parts;
    }
    for (long i = -1; i < count(); ++i)
        parts.push_back({i, i + 1});
    return parts;
}

Vec2 Cut::position(long place) const
{
    if (place < 0)
        return ev_.point(ends_[0]);
    if (place >= count())
        return ev_.point(ends_[1]);
    return locs_[std::size_t(place)].position;
}

/// Where a place is on the circle or, from its start, on the arc.
double Cut::angle(long place) const
{
    if (place < 0)
        return 0;
    if (place >= count())
        return circle_->end - circle_->start;
    return locs_[std::size_t(place)].key;
}

double Cut::distance(const Part &part, Vec2 p) const
{
    const Vec2 from = position(part.first), to = position(part.second);
    if (!circle_)
        return toSegment(p, from, to);
    double a = angleOn(*circle_, p);
    if (arc_)
        a = std::fmod(a - circle_->start + 720, 360);
    const double start = angle(part.first);
    double end = angle(part.second);
    if (end <= start)
        end += 360;
    if ((a >= start && a <= end) || (a + 360 >= start && a + 360 <= end))
        return std::abs((p - circle_->center).norm() - circle_->radius);
    return std::min((p - from).norm(), (p - to).norm());
}

std::size_t Cut::nearestPart(const std::vector<Part> &parts, Vec2 p) const
{
    double best = std::numeric_limits<double>::infinity();
    std::size_t which = 0;
    for (std::size_t k = 0; k < parts.size(); ++k)
        if (const double d = distance(parts[k], p); d < best) {
            best = d;
            which = k;
        }
    return which;
}

/// The anonymous record of the operation.
void Cut::addRecord()
{
    Feature cut;
    cut.type = "cut";
    cut.anonymous = true;
    cut.refs = {Ref{rq_.source, {}}};
    if (rq_.cutter)
        cut.refs.push_back(*rq_.cutter);
    cut.props = {{"kind", rq_.kind}};
    cut.layer = source_.layer; // what an operation makes stays there
    record_ = Ref{doc_.add(cut), {}};
}

/// The point at a place, made the first time unless one is there.
Ref Cut::point(long place)
{
    if (place < 0)
        return ends_[0];
    if (place >= count())
        return ends_[1];
    if (const auto it = points_.find(place); it != points_.end())
        return it->second;
    const Location &loc = locs_[std::size_t(place)];
    if (loc.point)
        return points_[place] = *loc.point;
    Feature p;
    p.type = "point";
    p.anonymous = true;
    p.params = {loc.position.x, loc.position.y};
    p.anchors = loc.anchors;
    p.layer = source_.layer;
    return points_[place] = Ref{doc_.add(p), {}};
}

Id Cut::addPart(const Part &part, std::size_t number)
{
    Feature f;
    f.construction = source_.construction;
    f.layer = source_.layer;
    // @impl 0f87-6b1c-26e7-0de1
    f.attributes = source_.attributes;
    f.style = source_.style;
    f.props = {{"operation", true}};
    if (!source_.anonymous)
        f.name = source_.name + "." + std::to_string(number);
    const Ref a = point(part.first), b = point(part.second);
    f.type = circle_ ? "arc" : "line";
    f.refs = circle_ ? std::vector<Ref>{record_, Ref{rq_.source, {}}, a, b}
                     : std::vector<Ref>{record_, a, b};
    if (!f.name.empty() && doc_.findByName(f.name))
        f.name.clear(); // taken: a generated name instead
    return doc_.add(f);
}

// @impl 0f87-6b22-88ef-7110
/// The parts of a wall's line are walls, which share its openings; the
/// wall, and its faces, rest with the line.
void cutWall(Document &doc, Feature wall, const std::vector<Id> &made)
{
    std::vector<Id> walls;
    for (Id part : made)
        walls.push_back(addWall(doc, part, wall));
    shareOpenings(doc, wall.id, walls);
    std::vector<Id> old{wall.id};
    while (!old.empty()) {
        Feature f = doc.get(old.back());
        old.pop_back();
        f.active = false;
        doc.replace(f);
        for (Id d : doc.dependents(f.id))
            if (const Feature &part = doc.get(d);
                doc.typeOf(part).isPart(part) && part.refs[0].id == f.id)
                old.push_back(d);
    }
}

json Cut::run()
{
    std::vector<Part> parts = divide();
    if (rq_.keep)
        parts = {parts[nearestPart(parts, *rq_.keep)]};
    addRecord();
    std::vector<Id> made;
    for (const Part &part : parts)
        made.push_back(addPart(part, made.size() + 1));
    source_.active = false;
    doc_.replace(source_);
    if (const Feature *on = wallOn(doc_, source_.id); on && on->active)
        cutWall(doc_, *on, made);
    return {{"cut", idToString(record_.id)}, {"parts", idList(doc_, made)}};
}

// @impl 0f87-6b19-72c5-40cd
json cutFeature(Session &s, CutRequest rq)
{
    // @impl 0f87-6b22-88ef-7110
    // A wall is cut by its line; its parts are walls.
    rq.source = axisOf(s.document(), rq.source);
    return Cut(s.document(), rq).run();
}

/// The features to copy for a selection: its geometry and what that is
/// built on, without constraints, annotations, guides, anchors or the
/// operations that produced them, in creation order.
std::vector<Feature> collect(const Document &doc, const std::set<Id> &ids)
{
    std::set<Id> keep;
    std::vector<Id> stack(ids.begin(), ids.end());
    // @impl 0f87-6b23-d30e-854b
    for (Id id : ids)
        if (const Feature &f = doc.get(id);
            f.type == "opening" && !ids.count(f.refs[0].id))
            throw Error("needs-wall", f.name + " is copied with its wall; "
                                               "alone, it is duplicated");
    while (!stack.empty()) {
        Id id = stack.back();
        stack.pop_back();
        const Feature &f = doc.get(id);
        if (doc.typeOf(f).role(f) != Role::Geometry || f.type == "cut")
            continue;
        if (!keep.insert(id).second)
            continue;
        // @impl 0f87-6b22-88ef-7110
        // With its parts, as the faces of a wall.
        for (Id d : doc.dependents(id))
            if (const Feature &part = doc.get(d);
                doc.typeOf(part).isPart(part))
                stack.push_back(d);
        for (const Ref &r : inputs(f))
            if (r.id != 0)
                stack.push_back(r.id);
    }
    // @impl 0f87-6b23-d30e-72b4
    // Each after what it uses, which may be newer.
    std::vector<Id> order;
    std::function<void(Id)> place = [&](Id id) {
        if (!keep.count(id) ||
            std::find(order.begin(), order.end(), id) != order.end())
            return;
        for (const Ref &r : inputs(doc.get(id)))
            place(r.id);
        order.push_back(id);
    };
    for (Id id : keep)
        place(id);
    std::vector<Feature> out;
    for (Id id : order) {
        Feature f = doc.get(id);
        if (firstInput(f) == 1) {
            f.refs.erase(f.refs.begin());
            f.props.erase("operation");
        }
        f.anchors.clear();
        out.push_back(std::move(f));
    }
    if (out.empty())
        throw Error("nothing-to-copy", "nothing in the selection is "
                                       "geometry");
    return out;
}

/// Adds copies of collected features, moved by a map, on the current
/// layer; returns the new identifier of each old one.
std::map<Id, Id> insert(Document &doc, const std::vector<Feature> &copies,
                        const Affine &map, bool keepNames)
{
    std::map<Id, Id> ids;
    for (Feature f : copies) {
        Id old = f.id;
        f.id = 0;
        f.layer = 0; // on the current layer, of the active tab
        for (Ref &r : f.refs) {
            if (r.id == 0)
                continue;
            auto it = ids.find(r.id);
            if (it == ids.end())
                throw Error("bad-clipboard", "a copied feature misses an "
                                             "input");
            r.id = it->second;
        }
        if (!f.anonymous && (!keepNames || doc.findByName(f.name)))
            f.name.clear();
        doc.typeOf(f).transform(f, map);
        ids[old] = doc.add(std::move(f));
    }
    return ids;
}

// @impl 0f87-6b1c-3f2d-be22
/// The clipboard of copied features, with the symbols they use, so that
/// they paste into another drawing.
json clipboardOf(const Document &doc, const std::vector<Feature> &copies)
{
    json features = json::array(), symbols = json::object();
    for (const Feature &f : copies) {
        features.push_back(featureToJson(f));
        for (const std::string &k : symbolKeys(f.style))
            if (auto it = doc.symbols().find(k); it != doc.symbols().end())
                symbols[k] = it->second;
    }
    return {{"unit", doc.unit()}, {"features", features},
            {"symbols", symbols}};
}

std::vector<Id> newIds(const std::map<Id, Id> &ids)
{
    std::vector<Id> v;
    for (const auto &[from, to] : ids)
        v.push_back(to);
    std::sort(v.begin(), v.end());
    return v;
}

/// geometry.split
json splitFeature(Session &s, const json &p)
{
    CutRequest rq;
    rq.source = featureArg(s.document(), required(p, "id"));
    for (const json &at : required(p, "at"))
        rq.at.push_back(pointArg(s.document(), at));
    rq.kind = "split";
    return cutFeature(s, rq);
}

/// geometry.cut
json cutByFeature(Session &s, const json &p)
{
    CutRequest rq;
    rq.source = featureArg(s.document(), required(p, "id"));
    rq.cutter = refArg(s.document(), required(p, "cutter"));
    rq.kind = "cut";
    return cutFeature(s, rq);
}

/// geometry.relimit
json relimit(Session &s, const json &p)
{
    CutRequest rq;
    rq.source = featureArg(s.document(), required(p, "id"));
    if (p.contains("cutter"))
        rq.cutter = refArg(s.document(), p.at("cutter"));
    for (const json &at : p.value("at", json::array()))
        rq.at.push_back(pointArg(s.document(), at));
    rq.keep = pointArg(s.document(), required(p, "keep"));
    rq.kind = "relimit";
    return cutFeature(s, rq);
}

/// The places of a cut, as the commands take them.
json cutPlaces()
{
    return arg::list(arg::position("A place, [x, y]"),
                     "Where to cut it: places on it");
}

void addCutCommands(Registry &r)
{
    r.addCommand(
        "geometry.split",
        "Splits a line or circle at locations on it; the parts share anonymous "
        "points there, anchored to it",
        arg::object({{"id", arg::feature("The line, circle or arc")},
                     {"at", cutPlaces()}}, {"id", "at"}),
        Access::Edits, splitFeature);
    r.addCommand(
        "geometry.cut",
        "Cuts a line or circle with a line, circle or point; the original "
        "stays, inactive",
        arg::object({{"id", arg::feature("The line, circle or arc")},
                     {"cutter", arg::input("What cuts it")}}, {"id", "cutter"}),
        Access::Edits, cutByFeature);
    r.addCommand(
        "geometry.relimit",
        "Like cut or split, keeping only the part nearest to keep",
        arg::object({{"id", arg::feature("The line, circle or arc")},
                     {"cutter", arg::input("What cuts it")},
                     {"at", cutPlaces()},
                     {"keep", arg::position(
                         "A place near the part to keep, [x, y]")}},
                    {"id", "keep"}),
        Access::Edits, relimit);
}

// @impl 0f87-6b19-72c5-7b11
/// geometry.symmetry
json symmetry(Session &s, const json &p)
{
    Document &doc = s.document();
    Evaluator ev(doc);
    Ref about = refArg(doc, required(p, "about"));
    Affine map;
    if (ev.shape(about) == Shape::Point) {
        map = Affine::central(ev.point(about));
    } else if (ev.shape(about) == Shape::Line) {
        Line l = ev.line(about);
        map = Affine::mirror(l.p, l.q - l.p);
    } else {
        throw Error("bad-params", "symmetry is about a line or a "
                                  "point");
    }
    std::vector<Feature> copies = collect(doc, idsArg(doc, p));
    std::map<Id, Id> ids = insert(doc, copies, map, false);
    std::vector<Id> constraints;
    if (p.value("constrained", false)) {
        for (const Feature &f : copies) {
            Ref a{f.id, {}}, b{ids[f.id], {}};
            if (f.type != "point") {
                bool own = (f.type == "circle" ||
                            f.type == "arc") &&
                           inputs(f).empty();
                if (!own)
                    continue; // its points are constrained
                a.vertex = b.vertex = "center";
            }
            Feature c;
            c.type = "symmetric";
            c.refs = {a, b, about};
            constraints.push_back(doc.add(c));
        }
    }
    return json{{"created", idList(doc, newIds(ids))},
                {"constraints", idList(doc, constraints)}};
}

// @impl 0f87-6b19-72c5-6944
/// edit.duplicate
json duplicate(Session &s, const json &p)
{
    Document &doc = s.document();
    Vec2 off = pointArg(doc, required(p, "offset"));
    // @impl 0f87-6b23-d30e-854b
    // An opening without its wall: another one, in that wall.
    std::set<Id> rest = idsArg(doc, p);
    std::vector<Id> made;
    for (Id id : std::set<Id>(rest))
        if (const Feature &f = doc.get(id);
            f.type == "opening" && !rest.count(f.refs[0].id)) {
            made.push_back(addOpeningLike(doc, id, off));
            rest.erase(id);
        }
    if (!rest.empty() || made.empty())
        for (Id id : newIds(insert(doc, collect(doc, rest),
                                   Affine::translation(off),
                                   false)))
            made.push_back(id);
    return json{{"created", idList(doc, made)}};
}

// @impl 0f87-6b19-72c5-d033
/// edit.copy
json copyFeatures(Session &s, const json &p)
{
    s.clipboard() = clipboardOf(
        s.document(),
        collect(s.document(), idsArg(s.document(), p)));
    return json{{"copied", s.clipboard()["features"].size()}};
}

// @impl 0f87-6b19-f781-17a4
/// edit.cut
json cutToClipboard(Session &s, const json &p)
{
    Document &doc = s.document();
    std::set<Id> ids = idsArg(doc, p);
    json clip = clipboardOf(doc, collect(doc, ids));
    json result = deleteFeatures(doc, ids, p);
    result["cut"] = clip["features"].size();
    s.clipboard() = std::move(clip);
    return result;
}

/// edit.paste
json paste(Session &s, const json &p)
{
    Document &doc = s.document();
    const json &clip = s.clipboard();
    if (!clip.contains("features"))
        throw Error("empty-clipboard", "the clipboard is empty");
    std::vector<Feature> copies;
    for (const json &j : clip["features"])
        copies.push_back(featureFromJson(j));
    if (clip.value("unit", doc.unit()) != doc.unit())
        throw Error("unsupported", "pasting between drawings of "
                                   "different units is not "
                                   "supported yet");
    const json symbols = clip.value("symbols", json::object());
    for (const auto &[key, svg] : symbols.items())
        doc.defineSymbol(key, svg.get<std::string>());
    Affine map;
    if (p.contains("offset"))
        map = Affine::translation(pointArg(doc, p.at("offset")));
    auto ids = insert(doc, copies, map, true);
    return json{{"created", idList(doc, newIds(ids))}};
}

void addCopyCommands(Registry &r)
{
    r.addCommand(
        "geometry.symmetry",
        "Creates the symmetric of features about a line (axial) or a point "
        "(central); with constrained, kept symmetric",
        arg::object({{"ids", arg::features()},
                     {"about", arg::input(
                         "The axis, a line, or the center, a point")},
                     {"constrained", arg::flag(
                         "Whether constraints keep the copies symmetric")}},
                    {"ids", "about"}),
        Access::Adds, symmetry);
    r.addCommand(
        "edit.duplicate",
        "Duplicates features, without their constraints or annotations, moved "
        "by offset (the GUI gives 5% of the view, right and down)",
        arg::object({{"ids", arg::features()},
                     {"offset", arg::position("The move, [dx, dy]")}},
                    {"ids", "offset"}),
        Access::Adds, duplicate);
    r.addCommand(
        "edit.copy",
        "Copies features to the clipboard, without their constraints or "
        "annotations",
        arg::object({{"ids", arg::features()}}, {"ids"}),
        Access::State, copyFeatures);
    r.addCommand(
        "edit.cut",
        "Copies features to the clipboard, then deletes them: a deletion, so "
        "what depends on them is resolved as by feature.delete (cascade, "
        "resolve)",
        arg::object({{"ids", arg::features()},
                     {"cascade", arg::cascade()},
                     {"resolve", arg::resolve()}}, {"ids"}),
        Access::Edits, cutToClipboard);
    r.addCommand(
        "edit.paste",
        "Pastes the clipboard at the same position, or moved by offset",
        arg::object({{"offset", arg::position(
                         "The move, [dx, dy]; none by default")}}),
        Access::Adds, paste);
}

// @impl 0f87-6b19-79bd-b2b8
/// Draws a chain of segments and arcs sharing their end points. An arc
/// starts tangent to the element before it, kept by a tangent
/// constraint, or along its direction when it is the first.
json polyline(Session &s, const json &p)
{
    Document &doc = s.document();
    const json &elements = required(p, "elements");
    if (!elements.is_array() || elements.empty())
        throw Error("bad-params", "a polyline has elements");
    Ref first = pointInput(doc, required(p, "start"));
    Ref prev = first;
    std::optional<Id> last;   // the element before
    std::optional<Vec2> tangent; // its direction at its end
    std::vector<Id> made, constraints;
    std::vector<json> steps(elements.begin(), elements.end());
    if (p.value("close", false))
        steps.push_back({{"close", true}});
    for (const json &e : steps) {
        Ref to = e.value("close", false) ? first
                                         : pointInput(doc, required(e, "to"));
        if (to == prev)
            throw Error("bad-params", "an element ends where it starts");
        Evaluator ev(doc);
        Vec2 a = ev.point(prev), b = ev.point(to);
        Feature f;
        if (!e.value("arc", false)) {
            f.type = "line";
            f.refs = {prev, to};
            tangent = b - a;
        } else {
            Vec2 t;
            if (e.contains("direction")) {
                t = pointArg(doc, e.at("direction"));
            } else if (tangent) {
                t = *tangent;
            } else {
                throw Error("bad-params", "a first arc needs a direction");
            }
            // The center is on the normal at the start, as far from both
            // ends; the arc turns left (counterclockwise) or right.
            Vec2 n{-t.y, t.x}, d = b - a;
            double tn = n.norm(), den = 2 * n.dot(d);
            if (tn < 1e-12 || std::abs(den) < 1e-9 * tn * d.norm())
                throw Error("arc-is-straight", "the arc's end is straight "
                                               "ahead: use a segment");
            Vec2 c = a + n * (d.dot(d) / den);
            bool left = den > 0;
            f.type = "arc";
            f.refs = left ? std::vector<Ref>{prev, to}
                          : std::vector<Ref>{to, prev};
            f.params = {c.x, c.y};
            Vec2 r = b - c; // the direction at the end
            tangent = left ? Vec2{-r.y, r.x} : Vec2{r.y, -r.x};
        }
        Id id = doc.add(f);
        made.push_back(id);
        if (f.type == "arc" && last && !e.contains("direction")) {
            Feature tc;
            tc.type = "tangent";
            tc.refs = {Ref{*last, {}}, Ref{id, {}}};
            doc.typeOf(tc).complete(tc, Evaluator(doc));
            constraints.push_back(doc.add(tc));
        }
        last = id;
        prev = to;
    }
    s.solve();
    return {{"created", idList(doc, made)},
            {"constraints", idList(doc, constraints)}};
}

void addPolylineCommand(Registry &r)
{
    const std::string point = "[x, y], or a point input as feature.create "
                              "takes them";
    const json element = {
        {"type", "object"},
        {"properties",
         {{"to", arg::any("Where it goes: " + point)},
          {"arc", arg::flag("Whether it is an arc")},
          {"direction", arg::position("An arc's direction where it starts, "
                                      "[dx, dy]; else the one of the "
                                      "element before")}}},
        {"required", {"to"}}};
    r.addCommand(
        "geometry.polyline",
        "Draws connected segments and arcs from start: each element goes to a "
        "point; with arc, it is an arc tangent to the element before (kept by "
        "a tangent constraint) or along direction (the drag); close ends at "
        "start",
        arg::object({{"start", arg::any("Where it starts: " + point)},
                     {"elements", arg::list(element, "The segments and arcs, "
                                                      "in order")},
                     {"close", arg::flag(
                         "Whether to end with a segment back to the start")}},
                    {"start", "elements"}),
        Access::Adds, polyline);
}

} // namespace

void registerOperations(Registry &registry)
{
    addCutCommands(registry);
    addCopyCommands(registry);
    addPolylineCommand(registry);
}

} // namespace dp::basic
