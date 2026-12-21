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

// @impl 0f87-6b19-b088-7850
json inputCandidates(const Document &doc, Vec2 at, double tol,
                     const Showing &showing)
{
    Evaluator ev(doc);
    json cands = json::array(), hits = json::array();
    std::vector<Vec2> exact; // places already a point or vertex
    auto label = [](const Feature &f) {
        return f.name.empty() ? f.type : f.name;
    };
    auto pos = [](Vec2 p) { return json::array({p.x, p.y}); };
    auto add = [&](json c, Vec2 p, int dof) {
        c["at"] = pos(p);
        c["dof"] = dof;
        c["distance"] = (p - at).norm();
        cands.push_back(std::move(c));
    };

    // The second point of an infinite line is no extremity of it.
    std::set<Id> notExtremities;
    for (const auto &[id, f] : doc.features())
        if (f.active && f.props.value("infinite", false) && f.refs.size() > 1)
            notExtremities.insert(f.refs[1].id);

    // @impl 0f87-6b19-f781-1cd0
    // A hidden layer offers nothing to a click; other tabs' geometry is
    // offered as the rest is, to snap and constrain to.
    std::vector<Curve> curves;
    std::set<std::string> guides;
    std::set<std::string> parts; // of another feature, such as a face
    std::map<std::string, int> dims; // what is under the mouse: 0, 1, 2
    for (const auto &[id, f] : doc.features()) {
        if (!f.active || !showing.offers(doc, f))
            continue;
        const FeatureType &t = doc.typeOf(f);
        Role role = t.role(f);
        if (role != Role::Geometry && role != Role::Guide)
            continue;
        if (role == Role::Guide)
            guides.insert(idToString(id));
        if (t.isPart(f))
            parts.insert(idToString(id));
        Ref ref{id, {}};
        Shape shape;
        try {
            shape = ev.shape(ref);
        } catch (const Error &) {
            continue;
        }
        try {
            if (shape == Shape::Point) {
                Vec2 p = ev.point(ref);
                double d = (p - at).norm();
                if (d <= tol) {
                    hits.push_back({{"id", idToString(id)}, {"distance", d}});
                    dims[idToString(id)] = 0;
                    if (!notExtremities.count(id)) {
                        add({{"kind", "point"},
                             {"input", idToString(id)},
                             {"label", label(f)}},
                            p, 0);
                        exact.push_back(p);
                    }
                }
                continue;
            }
            Curve k{id, shape, {}, {}};
            if (shape == Shape::Line)
                k.line = ev.line(ref);
            else if (shape == Shape::Circle)
                k.circle = ev.circle(ref);
            else {
                // @impl 0f87-6b22-88ef-7110
                // What covers the place, such as a wall: after all else.
                const auto areas = t.areas(f, ev);
                if (std::any_of(areas.begin(), areas.end(),
                                [&](const auto &a) {
                                    return inside(a, at);
                                })) {
                    hits.push_back(
                        {{"id", idToString(id)}, {"distance", 0.0}});
                    dims[idToString(id)] = 2;
                }
                continue;
            }
            curves.push_back(k);
        } catch (const Error &) {
            continue; // degenerate geometry
        }
    }
    // Vertices that are not points of their own.
    // Those of parts last: a wall's line before its face, where they are
    // at the same place.
    std::vector<Id> holders;
    for (bool part : {false, true})
        for (const auto &[id, f] : doc.features())
            if (doc.typeOf(f).isPart(f) == part)
                holders.push_back(id);
    for (Id id : holders) {
        const Feature &f = doc.get(id);
        if (!f.active || !showing.offers(doc, f) ||
            doc.typeOf(f).role(f) != Role::Geometry)
            continue;
        const FeatureType &t = doc.typeOf(f);
        for (const std::string &v : t.vertices(f)) {
            Vec2 p;
            try {
                p = t.vertex(f, v, ev);
            } catch (const Error &) {
                continue;
            }
            if ((p - at).norm() > tol)
                continue;
            bool taken = false;
            for (Vec2 e : exact)
                taken = taken || (e - p).norm() < 1e-9;
            if (taken)
                continue;
            json ref = {{"feature", idToString(id)}, {"vertex", v}};
            add({{"kind", "vertex"},
                 {"input", ref},
                 {"anchors", json::array({ref})},
                 {"label", v + "(" + label(f) + ")"}},
                p, 0);
            exact.push_back(p);
        }
    }
    // Curves: a point on one, and where two cross.
    std::vector<const Curve *> near;
    for (const Curve &k : curves) {
        auto q = nearest(k, at);
        if (!q || (*q - at).norm() > tol)
            continue;
        near.push_back(&k);
        const Feature &f = doc.get(k.id);
        double d = (*q - at).norm();
        hits.push_back({{"id", idToString(k.id)}, {"distance", d}});
        dims[idToString(k.id)] = 1;
        std::string id = idToString(k.id);
        add({{"kind", "on"},
             {"input", {{"on", id}, {"at", pos(*q)}}},
             {"anchors", json::array({id})},
             {"label", label(f)}},
            *q, 1);
    }
    for (std::size_t i = 0; i < near.size(); ++i)
        for (std::size_t j = i + 1; j < near.size(); ++j)
            for (Vec2 p : crossings(*near[i], *near[j])) {
                if ((p - at).norm() > tol || !onCurve(*near[i], p) ||
                    !onCurve(*near[j], p))
                    continue;
                bool taken = false;
                for (Vec2 e : exact)
                    taken = taken || (e - p).norm() < 1e-9;
                if (taken)
                    continue;
                std::string a = idToString(near[i]->id),
                            b = idToString(near[j]->id);
                add({{"kind", "intersection"},
                     {"input", {{"intersect", {a, b}}, {"at", pos(p)}}},
                     {"anchors", json::array({a, b})},
                     {"label", label(doc.get(near[i]->id)) + " x " +
                                   label(doc.get(near[j]->id))}},
                    p, 0);
                exact.push_back(p);
            }
    // Anywhere: a free point.
    add({{"kind", "free"}, {"input", pos(at)}, {"label", ""}}, at, 2);

    // @impl 0f87-6b1a-81cd-394b
    // What the mouse takes first: geometry before guides, then the
    // lower dimension (a point before a curve), then the nearer, then,
    // at the same place, what is a feature by itself before a part of
    // another (a wall's line before its face), then the newer (ids grow
    // with time). Distances are compared to a nanometre, so that
    // coincident shapes tie.
    auto place = [](const json &c) {
        return std::llround(c["distance"].get<double>() * 1e9);
    };
    auto idsOf = [](const json &c) {
        std::vector<std::string> ids;
        if (c.contains("anchors")) {
            for (const json &a : c["anchors"]) {
                if (a.is_string())
                    ids.push_back(a);
                else if (a.is_object() && a.contains("feature"))
                    ids.push_back(a["feature"]);
            }
        }
        if (c["kind"] == "point")
            ids.push_back(c["input"]);
        return ids;
    };
    auto guideIn = [&](const std::vector<std::string> &ids) {
        return std::any_of(ids.begin(), ids.end(), [&](const auto &id) {
            return guides.count(id) > 0;
        });
    };
    // @impl 0f87-6b29-6726-8bb6
    auto partIn = [&](const std::vector<std::string> &ids) {
        return std::any_of(ids.begin(), ids.end(), [&](const auto &id) {
            return parts.count(id) > 0;
        });
    };
    auto newest = [](const std::vector<std::string> &ids) {
        Id n = 0;
        for (const std::string &id : ids)
            n = std::max(n, idFromString(id));
        return n;
    };
    auto candKey = [&](const json &c) {
        std::vector<std::string> ids = idsOf(c);
        // Newest first: the id negated, as an ascending key.
        return std::tuple(c["dof"].get<int>(), guideIn(ids), place(c),
                          partIn(ids), ~newest(ids));
    };
    std::stable_sort(cands.begin(), cands.end(),
                     [&](const json &a, const json &b) {
                         return candKey(a) < candKey(b);
                     });
    auto hitKey = [&](const json &h) {
        std::string id = h["id"];
        return std::tuple(guides.count(id) > 0, dims.at(id), place(h),
                          parts.count(id) > 0, ~idFromString(id));
    };
    std::stable_sort(hits.begin(), hits.end(),
                     [&](const json &a, const json &b) {
                         return hitKey(a) < hitKey(b);
                     });
    return {{"candidates", cands}, {"features", hits}};
}

} // namespace dp
