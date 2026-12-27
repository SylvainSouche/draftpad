// What is offered to a click: the points, vertices, curves and crossings
// near a place, and the features under it.
#include "Candidates.h"

#include <dp/Document.h>
#include <dp/Error.h>
#include <dp/Evaluator.h>
#include <dp/Id.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <tuple>
#include <vector>
#include <numbers>

namespace dp {

namespace {

using json = nlohmann::json;

/// A curve a point can be put on: a line or a circle, its feature.
struct Curve {
    Id id;
    Shape shape;
    Line line;
    Circle circle;
};

double angleOf(Vec2 v) { return std::atan2(v.y, v.x) * 180 / std::numbers::pi; }

/// Whether an angle lies within an arc's sweep.
bool inSweep(const Circle &c, double a)
{
    if (!c.arc)
        return true;
    double sweep = std::fmod(c.end - c.start + 720, 360);
    if (sweep < 1e-12)
        sweep = 360;
    return std::fmod(a - c.start + 720, 360) <= sweep + 1e-9;
}

/// Whether a point of a curve's carrier lies on the curve itself.
bool onCurve(const Curve &k, Vec2 p)
{
    if (k.shape == Shape::Line) {
        if (k.line.infinite)
            return true;
        Vec2 d = k.line.q - k.line.p;
        double t = (p - k.line.p).dot(d) / std::max(d.dot(d), 1e-24);
        return t >= -1e-9 && t <= 1 + 1e-9;
    }
    return inSweep(k.circle, angleOf(p - k.circle.center));
}

/// Whether a place is inside a polygon.
bool inside(const std::vector<Vec2> &polygon, Vec2 p)
{
    bool in = false;
    for (std::size_t i = 0, n = polygon.size(); i < n; ++i) {
        const Vec2 a = polygon[i], b = polygon[(i + 1) % n];
        if ((a.y > p.y) != (b.y > p.y) &&
            p.x < a.x + (b.x - a.x) * (p.y - a.y) / (b.y - a.y))
            in = !in;
    }
    return in;
}

/// The nearest point of a curve, if the curve reaches there.
std::optional<Vec2> nearest(const Curve &k, Vec2 p)
{
    if (k.shape == Shape::Line) {
        Vec2 d = k.line.q - k.line.p;
        double dd = d.dot(d);
        if (dd < 1e-24)
            return std::nullopt;
        double t = (p - k.line.p).dot(d) / dd;
        if (!k.line.infinite)
            t = std::clamp(t, 0.0, 1.0);
        return k.line.p + d * t;
    }
    Vec2 v = p - k.circle.center;
    double n = v.norm();
    if (n < 1e-12)
        return std::nullopt;
    Vec2 q = k.circle.center + v * (k.circle.radius / n);
    if (inSweep(k.circle, angleOf(v)))
        return q;
    // Off an arc's sweep: its nearer end.
    auto end = [&](double deg) {
        double a = deg * std::numbers::pi / 180;
        return k.circle.center +
               Vec2{std::cos(a), std::sin(a)} * k.circle.radius;
    };
    Vec2 s = end(k.circle.start), e = end(k.circle.end);
    return (s - p).norm() < (e - p).norm() ? s : e;
}

/// Where the carriers of two curves cross.
std::vector<Vec2> crossings(const Curve &a, const Curve &b)
{
    std::vector<Vec2> out;
    auto lineCircle = [&](const Line &l, const Circle &c) {
        Vec2 d = l.q - l.p, f = l.p - c.center;
        double A = d.dot(d), B = 2 * f.dot(d),
               C = f.dot(f) - c.radius * c.radius;
        double disc = B * B - 4 * A * C;
        if (A < 1e-24 || disc < -1e-12 * std::max(1.0, B * B))
            return;
        disc = std::sqrt(std::max(0.0, disc));
        for (double s : {-1.0, 1.0})
            out.push_back(l.p + d * ((-B + s * disc) / (2 * A)));
    };
    if (a.shape == Shape::Line && b.shape == Shape::Line) {
        Vec2 da = a.line.q - a.line.p, db = b.line.q - b.line.p;
        double den = da.cross(db);
        if (std::abs(den) > 1e-12 * std::max(1.0, da.norm() * db.norm()))
            out.push_back(a.line.p +
                          da * ((b.line.p - a.line.p).cross(db) / den));
    } else if (a.shape == Shape::Line) {
        lineCircle(a.line, b.circle);
    } else if (b.shape == Shape::Line) {
        lineCircle(b.line, a.circle);
    } else {
        const Circle &c = a.circle, &e = b.circle;
        Vec2 d = e.center - c.center;
        double n = d.norm();
        if (n < 1e-12 || n > c.radius + e.radius + 1e-9 ||
            n < std::abs(c.radius - e.radius) - 1e-9)
            return out;
        double x = (n * n + c.radius * c.radius - e.radius * e.radius) /
                   (2 * n);
        double h = std::sqrt(std::max(0.0, c.radius * c.radius - x * x));
        Vec2 u = d * (1 / n), perp{-u.y, u.x};
        out.push_back(c.center + u * x + perp * h);
        out.push_back(c.center + u * x - perp * h);
    }
    return out;
}

} // namespace

// @impl 0f87-6b1f-f1df-5886
std::optional<Vec2> rayOnCurve(const Document &doc, const Ref &curve,
                               Vec2 from, Vec2 dir, Vec2 near)
{
    Evaluator ev(doc);
    Curve k{curve.id, ev.shape(curve), {}, {}};
    if (k.shape == Shape::Line)
        k.line = ev.line(curve);
    else if (k.shape == Shape::Circle)
        k.circle = ev.circle(curve);
    else
        return std::nullopt;
    Curve ray{0, Shape::Line, {}, {}};
    ray.line.p = from;
    ray.line.q = from + dir;
    ray.line.infinite = true;
    std::optional<Vec2> best;
    for (Vec2 p : crossings(ray, k))
        if ((p - from).dot(dir) > 1e-9 && onCurve(k, p) &&
            (!best || (p - near).norm() < (*best - near).norm()))
            best = p;
    return best;
}

// @impl 0f87-6b1a-a49c-c727
bool Showing::offers(const Document &doc, const Feature &f) const
{
    if (f.hidden != hidden || (!allLayers && !doc.visible(f)))
        return false;
    const Tab *tab = doc.tabOf(f);
    return otherTabs || !tab || tab->id == doc.activeTab();
}

namespace {

/// What is offered at a place, gathered a kind at a time: points, areas,
/// vertices, curves, crossings, and the place itself.
class Search {
public:
    Search(const Document &doc, Vec2 at, double tol, const Showing &showing)
        : doc_(doc), ev_(doc), at_(at), tol_(tol), showing_(showing)
    {
    }
    json run();

private:
    void addShapes();
    void addShape(const Feature &f, Shape shape);
    void addPoint(const Feature &f);
    void addArea(const Feature &f);
    void addVertices(const Feature &f);
    void addCurves();
    void addCrossings(const Curve &a, const Curve &b);
    void sort();

    /// Whether the place is near, and no other point is there already.
    bool isNew(Vec2 p) const;
    void add(json c, Vec2 p, int dof);
    void hit(Id id, double distance, int dimension);
    bool isAny(const std::vector<std::string> &ids,
               const std::set<std::string> &of) const;

    const Document &doc_;
    Evaluator ev_;
    Vec2 at_;
    double tol_;
    const Showing &showing_;

    json cands_ = json::array(), hits_ = json::array();
    std::vector<Vec2> exact_;   ///< Places already a point or vertex.
    std::vector<Curve> curves_; ///< Those offered, near or not.
    /// The second points of infinite lines, no extremities of them.
    std::set<Id> notExtremities_;
    std::set<std::string> guides_;
    std::set<std::string> parts_; ///< Of another feature, as a face is.
    std::map<std::string, int> dims_; ///< Of what is hit: 0, 1 or 2.
};

std::string labelOf(const Feature &f)
{
    return f.name.empty() ? f.type : f.name;
}

json toJson(Vec2 p) { return json::array({p.x, p.y}); }

void Search::add(json c, Vec2 p, int dof)
{
    c["at"] = toJson(p);
    c["dof"] = dof;
    c["distance"] = (p - at_).norm();
    cands_.push_back(std::move(c));
}

void Search::hit(Id id, double distance, int dimension)
{
    hits_.push_back({{"id", idToString(id)}, {"distance", distance}});
    dims_[idToString(id)] = dimension;
}

bool Search::isNew(Vec2 p) const
{
    return (p - at_).norm() <= tol_ &&
           std::none_of(exact_.begin(), exact_.end(),
                        [&](Vec2 e) { return (e - p).norm() < 1e-9; });
}

void Search::addPoint(const Feature &f)
{
    const Vec2 p = ev_.point(Ref{f.id, {}});
    const double d = (p - at_).norm();
    if (d > tol_)
        return;
    hit(f.id, d, 0);
    if (notExtremities_.count(f.id))
        return;
    add({{"kind", "point"},
         {"input", idToString(f.id)},
         {"label", labelOf(f)}},
        p, 0);
    exact_.push_back(p);
}

// @impl 0f87-6b22-88ef-7110
/// What covers the place, such as a wall: after all else.
void Search::addArea(const Feature &f)
{
    const auto areas = doc_.typeOf(f).areas(f, ev_);
    if (std::any_of(areas.begin(), areas.end(),
                    [&](const auto &a) { return inside(a, at_); }))
        hit(f.id, 0, 2);
}

void Search::addShape(const Feature &f, Shape shape)
{
    const Ref ref{f.id, {}};
    if (shape == Shape::Point)
        addPoint(f);
    else if (shape == Shape::Line)
        curves_.push_back({f.id, shape, ev_.line(ref), {}});
    else if (shape == Shape::Circle)
        curves_.push_back({f.id, shape, {}, ev_.circle(ref)});
    else
        addArea(f);
}

// @impl 0f87-6b19-f781-1cd0
/// A hidden layer offers nothing to a click; other tabs' geometry is
/// offered as the rest is, to snap and constrain to.
void Search::addShapes()
{
    // (A type that knows no such property lets it hold anything.)
    for (const auto &[id, f] : doc_.features())
        if (f.active && f.refs.size() > 1 &&
            f.props.value("infinite", json()) == true)
            notExtremities_.insert(f.refs[1].id);
    for (const auto &[id, f] : doc_.features()) {
        if (!f.active || !showing_.offers(doc_, f))
            continue;
        const FeatureType &t = doc_.typeOf(f);
        const Role role = t.role(f);
        if (role != Role::Geometry && role != Role::Guide)
            continue;
        if (role == Role::Guide)
            guides_.insert(idToString(id));
        if (t.isPart(f))
            parts_.insert(idToString(id));
        try {
            addShape(f, ev_.shape(Ref{id, {}}));
        } catch (const Error &) {
            continue; // degenerate geometry
        }
    }
}

/// The vertices that are not points of their own.
void Search::addVertices(const Feature &f)
{
    const FeatureType &t = doc_.typeOf(f);
    if (!f.active || !showing_.offers(doc_, f) ||
        t.role(f) != Role::Geometry)
        return;
    for (const std::string &v : t.vertices(f)) {
        Vec2 p;
        try {
            p = t.vertex(f, v, ev_);
        } catch (const Error &) {
            continue;
        }
        if (!isNew(p))
            continue;
        const json ref = {{"feature", idToString(f.id)}, {"vertex", v}};
        add({{"kind", "vertex"},
             {"input", ref},
             {"anchors", json::array({ref})},
             {"label", v + "(" + labelOf(f) + ")"}},
            p, 0);
        exact_.push_back(p);
    }
}

/// A point on each curve near, and where two cross.
void Search::addCurves()
{
    std::vector<const Curve *> near;
    for (const Curve &k : curves_) {
        const auto q = nearest(k, at_);
        if (!q || (*q - at_).norm() > tol_)
            continue;
        near.push_back(&k);
        hit(k.id, (*q - at_).norm(), 1);
        const std::string id = idToString(k.id);
        add({{"kind", "on"},
             {"input", {{"on", id}, {"at", toJson(*q)}}},
             {"anchors", json::array({id})},
             {"label", labelOf(doc_.get(k.id))}},
            *q, 1);
    }
    for (std::size_t i = 0; i < near.size(); ++i)
        for (std::size_t j = i + 1; j < near.size(); ++j)
            addCrossings(*near[i], *near[j]);
}

void Search::addCrossings(const Curve &a, const Curve &b)
{
    const std::string ida = idToString(a.id), idb = idToString(b.id);
    for (Vec2 p : crossings(a, b)) {
        if (!onCurve(a, p) || !onCurve(b, p) || !isNew(p))
            continue;
        add({{"kind", "intersection"},
             {"input", {{"intersect", {ida, idb}}, {"at", toJson(p)}}},
             {"anchors", json::array({ida, idb})},
             {"label", labelOf(doc_.get(a.id)) + " x " +
                           labelOf(doc_.get(b.id))}},
            p, 0);
        exact_.push_back(p);
    }
}

/// The features a candidate is made of.
std::vector<std::string> idsOf(const json &c)
{
    std::vector<std::string> ids;
    if (c.contains("anchors"))
        for (const json &a : c["anchors"]) {
            if (a.is_string())
                ids.push_back(a);
            else if (a.is_object() && a.contains("feature"))
                ids.push_back(a["feature"]);
        }
    if (c["kind"] == "point")
        ids.push_back(c["input"]);
    return ids;
}

/// The newest of them, as a key that puts it first.
Id newestFirst(const std::vector<std::string> &ids)
{
    Id n = 0;
    for (const std::string &id : ids)
        n = std::max(n, idFromString(id));
    return ~n;
}

/// A distance to a nanometre, so that coincident shapes tie.
long long roundedDistance(const json &c)
{
    return std::llround(c["distance"].get<double>() * 1e9);
}

bool Search::isAny(const std::vector<std::string> &ids,
                   const std::set<std::string> &of) const
{
    return std::any_of(ids.begin(), ids.end(), [&](const std::string &id) {
        return of.count(id) > 0;
    });
}

// @impl 0f87-6b1a-81cd-394b
// @impl 0f87-6b29-6726-8bb6
/// What the mouse takes first: geometry before guides, then the lower
/// dimension (a point before a curve), then the nearer, then, at the
/// same place, what is a feature by itself before a part of another (a
/// wall's line before its face), then the newer (ids grow with time).
void Search::sort()
{
    auto candidateKey = [&](const json &c) {
        const std::vector<std::string> ids = idsOf(c);
        return std::tuple(c["dof"].get<int>(), isAny(ids, guides_),
                          roundedDistance(c), isAny(ids, parts_),
                          newestFirst(ids));
    };
    auto hitKey = [&](const json &h) {
        const std::string id = h["id"];
        return std::tuple(guides_.count(id) > 0, dims_.at(id),
                          roundedDistance(h), parts_.count(id) > 0,
                          newestFirst({id}));
    };
    std::stable_sort(cands_.begin(), cands_.end(),
                     [&](const json &a, const json &b) {
                         return candidateKey(a) < candidateKey(b);
                     });
    std::stable_sort(hits_.begin(), hits_.end(),
                     [&](const json &a, const json &b) {
                         return hitKey(a) < hitKey(b);
                     });
}

json Search::run()
{
    addShapes();
    // The vertices of parts last: a wall's line before its face, where
    // they are at the same place.
    for (bool part : {false, true})
        for (const auto &[id, f] : doc_.features())
            if (doc_.typeOf(f).isPart(f) == part)
                addVertices(f);
    addCurves();
    // Anywhere: a free point.
    add({{"kind", "free"}, {"input", toJson(at_)}, {"label", ""}}, at_, 2);
    sort();
    return {{"candidates", cands_}, {"features", hits_}};
}

} // namespace

// @impl 0f87-6b19-b088-7850
json inputCandidates(const Document &doc, Vec2 at, double tol,
                     const Showing &showing)
{
    return Search(doc, at, tol, showing).run();
}

} // namespace dp
