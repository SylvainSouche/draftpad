// Walls: lines given a width, and the openings in them.
//
// A wall has a line as input, its axis, and stays on it. Its two faces
// are anonymous features of their own, so that they are snapped to,
// constrained and measured as any line is. How walls join is worked out
// from where their axes meet: nothing of it is stored. Only walls of one
// layer join: another layer may be another floor.
//
// An opening is a layer over the split of a wall at its two sides. It is
// a part of the wall, and has parts in turn: its sides, and the faces of
// the stretch of wall after it, up to the next opening or the end; the
// first stretch's are the wall's own. So the split is always what the
// openings say, and goes with them.
#include "Basic.h"

#include <dp/CommandArgs.h>
#include <dp/Document.h>
#include <dp/Schema.h>
#include <dp/Session.h>
#include <dp/Units.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <numbers>
#include <optional>
#include <set>
#include <tuple>

namespace dp::basic {

namespace arg = schema;

namespace {

using json = nlohmann::json;

// @impl 0f87-6b23-d30e-854b
/// An opening, from where to where it is along its wall's axis.
struct Opening {
    Id id = 0;
    double from = 0, to = 0;
};

/// A wall's axis and what is on each side of it, then its corners.
struct Wall {
    Id id = 0, layer = 0;
    Vec2 p, q, d;               ///< The axis's ends and unit direction.
    double length = 0;          ///< Of the axis.
    double left = 0, right = 0; ///< The width on each side.
    std::vector<Ref> ends;      ///< The points at the ends.
    bool active = true;
    /// The ends of its faces: at p, then at q.
    Vec2 leftAt[2], rightAt[2];

    std::vector<Opening> openings; ///< Along the axis.

    double width() const { return left + right; }
    double along(Vec2 x) const { return (x - p).dot(d); }
    Vec2 onLeft(double t) const { return p + d * t + Vec2{-d.y, d.x} * left; }
    Vec2 onRight(double t) const
    {
        return p + d * t - Vec2{-d.y, d.x} * right;
    }
    /// Between which an opening fits: clear of the corners.
    double first() const
    {
        return std::max(along(leftAt[0]), along(rightAt[0]));
    }
    double last() const
    {
        return std::min(along(leftAt[1]), along(rightAt[1]));
    }
};

/// A wall as it leaves a place: its direction from there, what is on
/// its left and right seen that way, and how far it goes.
struct Arm {
    Vec2 from, u;
    double left, right, length;
};

/// How near, in widths, the ends of two axes meet.
constexpr double kMeets = 1e-3;
/// How far from the axes' meeting, in widths, a corner may go: a
/// sharper one is cut square.
constexpr double kMitre = 4;

Vec2 leftOf(Vec2 u) { return {-u.y, u.x}; }

/// The angle from one direction to another, counterclockwise: in
/// [0, 2 pi).
double turn(Vec2 a, Vec2 b)
{
    double t = std::atan2(a.cross(b), a.dot(b));
    return t < 0 ? t + 2 * std::numbers::pi : t;
}

/// Where the left face of an arm meets the right face of the next one
/// counterclockwise; none when they are in line, or too sharp.
std::optional<Vec2> corner(const Arm &a, const Arm &b)
{
    const double cross = a.u.cross(b.u);
    if (std::abs(cross) < 1e-6)
        return std::nullopt;
    const Vec2 pa = a.from + leftOf(a.u) * a.left;
    const Vec2 pb = b.from - leftOf(b.u) * b.right;
    const Vec2 x = pa + a.u * ((pb - pa).cross(b.u) / cross);
    const double most =
        kMitre * std::max(a.left + a.right, b.left + b.right);
    if ((x - a.from).norm() > most || (x - b.from).norm() > most ||
        (x - a.from).dot(a.u) > a.length || (x - b.from).dot(b.u) > b.length)
        return std::nullopt;
    return x;
}

/// Works out a wall's corners at one end, among the other walls.
void join(Wall &w, int end, const std::vector<const Wall *> &all)
{
    const Vec2 at = end ? w.q : w.p;
    const Arm own = end ? Arm{at, w.d * -1, w.right, w.left, w.length}
                        : Arm{at, w.d, w.left, w.right, w.length};
    std::vector<Arm> others;
    for (const Wall *other : all) {
        const Wall &o = *other;
        const double near = kMeets * std::max(w.width(), o.width());
        bool met = false;
        for (int e = 0; e < 2; ++e) {
            const Vec2 from = e ? o.q : o.p;
            if (!(o.ends[e] == w.ends[end]) && (from - at).norm() > near)
                continue;
            others.push_back(e ? Arm{from, o.d * -1, o.right, o.left,
                                     o.length}
                               : Arm{from, o.d, o.left, o.right,
                                     o.length});
            met = true;
        }
        if (met)
            continue;
        // Against the side of a wall, anywhere within its width: that
        // one goes on both ways.
        const double t = (at - o.p).dot(o.d), off = o.d.cross(at - o.p);
        if (t <= 0 || t >= o.length || off > o.left + near ||
            off < -o.right - near)
            continue;
        const Vec2 on = o.p + o.d * t;
        others.push_back({on, o.d, o.left, o.right, o.length - t});
        others.push_back({on, o.d * -1, o.right, o.left, t});
    }
    // The neighbors on each side; a wall over this one is none.
    const Arm *next = nullptr, *previous = nullptr;
    double least = 0, most = 0;
    const double over = 1e-3;
    for (const Arm &o : others) {
        const double a = turn(own.u, o.u);
        if (a < over || a > 2 * std::numbers::pi - over)
            continue;
        if (!next || a < least) {
            next = &o;
            least = a;
        }
        if (!previous || a > most) {
            previous = &o;
            most = a;
        }
    }
    Vec2 l = at + leftOf(own.u) * own.left;
    Vec2 r = at - leftOf(own.u) * own.right;
    if (next)
        l = corner(own, *next).value_or(l);
    if (previous)
        r = corner(*previous, own).value_or(r);
    w.leftAt[end] = end ? r : l;
    w.rightAt[end] = end ? l : r;
}

// @impl 0f87-6b29-6dfd-a4af
/// What of the walls of a document does not change when things move very
/// little: which there are, and which may meet which.
struct WallIndex {
    struct Entry {
        std::vector<Id> near;     ///< The walls that may meet it.
        std::vector<Id> openings; ///< In it, as they were made.
    };
    std::map<Id, Entry> walls;
};

/// A wall as its axis has it, neither joined nor with its openings.
/// @throws dp::Error when its axis is no line of some length
Wall wallAlone(const Evaluator &ev, const Feature &f)
{
    const Feature &axis = ev.feature(f.refs.at(0).id);
    const Line l = ev.line(f.refs[0]);
    Wall w;
    w.id = f.id;
    // @impl 0f87-6b2a-7c49-fa41
    w.layer = f.layer;
    w.p = l.p;
    w.q = l.q;
    w.d = direction(l);
    w.length = (l.q - l.p).norm();
    w.ends = inputs(axis);
    w.active = f.active;
    const double width = f.props.at("width");
    const std::string side = f.props.value("side", "center");
    w.left = side == "center" ? width / 2 : side == "left" ? width : 0;
    w.right = width - w.left;
    if (w.ends.size() != 2)
        throw Error("degenerate", "a wall is on a line with two ends");
    return w;
}

const WallIndex &wallIndex(const Evaluator &ev)
{
    std::shared_ptr<void> &kept = ev.structure("basic.walls");
    if (kept)
        return *static_cast<const WallIndex *>(kept.get());
    auto made = std::make_shared<WallIndex>();
    kept = made; // empty meanwhile: an axis built on a face has none
    std::vector<Wall> all;
    std::vector<std::pair<Id, Id>> openings;
    for (const auto &[id, f] : ev.document().features()) {
        if (f.type == "opening")
            openings.emplace_back(f.refs.at(0).id, id);
        if (f.type != "wall")
            continue;
        try {
            all.push_back(wallAlone(ev, f));
        } catch (const Error &) {
            continue; // degenerate: no wall there
        }
    }
    // A grid with cells no smaller than a wall is wide, each with the
    // walls that go through it or next to it: what an end meets is in
    // the end's own cell.
    double total = 0, widest = 0;
    for (const Wall &w : all) {
        total += w.length;
        widest = std::max(widest, w.width());
    }
    const double cell =
        all.empty() ? 1 : std::max(2 * widest, total / all.size());
    using Cell = std::tuple<Id, long long, long long>;
    auto cellOf = [&](const Wall &w, Vec2 at) {
        return Cell{w.layer, std::llround(at.x / cell),
                    std::llround(at.y / cell)};
    };
    std::map<Cell, std::vector<const Wall *>> grid;
    for (const Wall &w : all) {
        if (!w.active)
            continue;
        const int steps = int(w.length / (cell / 2)) + 1;
        std::set<Cell> through;
        for (int k = 0; k <= steps; ++k) {
            const auto [layer, x, y] =
                cellOf(w, w.p + (w.q - w.p) * (double(k) / steps));
            for (int dx = -1; dx <= 1; ++dx)
                for (int dy = -1; dy <= 1; ++dy)
                    through.insert({layer, x + dx, y + dy});
        }
        for (const Cell &c : through)
            grid[c].push_back(&w);
    }
    for (const Wall &w : all) {
        std::set<Id> near;
        if (w.active)
            for (Vec2 end : {w.p, w.q})
                if (auto it = grid.find(cellOf(w, end)); it != grid.end())
                    for (const Wall *o : it->second) {
                        // As far as it matters: its strip, and as much
                        // again.
                        const double t = std::clamp((end - o->p).dot(o->d),
                                                    0.0, o->length);
                        if (o->id != w.id &&
                            (end - (o->p + o->d * t)).norm() <=
                                2 * (w.width() + o->width()))
                            near.insert(o->id);
                    }
        made->walls[w.id].near.assign(near.begin(), near.end());
    }
    for (const auto &[wall, id] : openings)
        if (auto it = made->walls.find(wall); it != made->walls.end())
            it->second.openings.push_back(id);
    return *made;
}

/// The walls worked out so far, alone and joined.
struct Walls {
    std::map<Id, Wall> alone, joined;
};

/// A wall, joined to those it meets, with its openings.
// @impl 0f87-6b22-88ef-7110
const Wall &wallOf(const Evaluator &ev, Id id)
{
    const auto &index = wallIndex(ev).walls;
    const auto entry = index.find(id);
    if (entry == index.end())
        throw Error("degenerate", "a wall has a line of some length");
    std::shared_ptr<void> &memo = ev.memo("basic.walls");
    if (!memo)
        memo = std::make_shared<Walls>();
    Walls &made = *static_cast<Walls *>(memo.get());
    if (auto it = made.joined.find(id); it != made.joined.end())
        return it->second;
    auto alone = [&](Id which) -> const Wall & {
        auto it = made.alone.find(which);
        if (it == made.alone.end())
            it = made.alone.emplace(which, wallAlone(ev, ev.feature(which)))
                     .first;
        return it->second;
    };
    Wall w = alone(id);
    std::vector<const Wall *> near;
    for (Id o : entry->second.near)
        near.push_back(&alone(o));
    join(w, 0, near);
    join(w, 1, near);
    // @impl 0f87-6b23-d30e-854b
    for (Id opening : entry->second.openings) {
        const Feature &f = ev.feature(opening);
        if (f.active != w.active)
            continue;
        const double width = f.props.at("width"), at = f.params.at(0);
        const double from = f.props.value("from", "start") == "end"
                                ? w.length - at - width
                                : at;
        w.openings.push_back({opening, from, from + width});
    }
    std::stable_sort(w.openings.begin(), w.openings.end(),
                     [](const Opening &a, const Opening &b) {
                         return a.from < b.from;
                     });
    return made.joined.emplace(id, std::move(w)).first->second;
}

// @impl 0f87-6b22-88ef-7110
class WallType : public FeatureType {
public:
    std::string name() const override { return "wall"; }
    std::vector<PropSpec> props() const override
    {
        return {{"width", PropKind::Number, "How wide it is"},
                {"side", PropKind::Text, "Which side of its line it is on",
                 {"center", "left", "right"}}};
    }
    std::string description() const override
    {
        return "A wall on a line, props.width wide: props.side is center, "
               "left or right of the line, from its start to its end. Made "
               "by geometry.wall, with its faces";
    }
    Role role(const Feature &) const override { return Role::Geometry; }
    std::vector<ParamSpec> params(const Feature &) const override
    {
        return {};
    }
    std::vector<std::pair<std::string, ValueKind>>
    valueProps(const Feature &) const override
    {
        return {{"width", ValueKind::Length}};
    }
    void validate(const Feature &f, const Evaluator &ev) const override
    {
        expectRefs(f, 1, 1);
        const Ref &r = f.refs[0];
        if (r.id == 0 || ev.feature(r.id).type != "line" ||
            ev.feature(r.id).props.value("infinite", false))
            badFeature(f, "is on a line with two ends");
        const json width = f.props.value("width", json());
        if (!width.is_number() || !(width.get<double>() > 0) ||
            !std::isfinite(width.get<double>()))
            badFeature(f, "needs a positive width");
        const json side = f.props.value("side", json("center"));
        if (side != "center" && side != "left" && side != "right")
            badFeature(f, "has its side center, left or right");
    }
    void complete(Feature &f, const Evaluator &ev) const override
    {
        if (!f.props.contains("width"))
            f.props["width"] = 200 / unitInMm(ev.document().unit());
        if (!f.props.contains("side"))
            f.props["side"] = "center";
    }
    void transform(Feature &f, const Affine &m) const override
    {
        const std::string side = f.props.value("side", "center");
        if (m.mirrors() && side != "center")
            f.props["side"] = side == "left" ? "right" : "left";
    }
    std::vector<std::vector<Vec2>>
    areas(const Feature &f, const Evaluator &ev) const override
    {
        // Between the openings. Through the axis's ends, so that three
        // walls or more that meet leave no hole between them.
        const Wall &w = wallOf(ev, f.id);
        std::vector<std::vector<Vec2>> out;
        std::vector<Vec2> open{w.leftAt[0], w.p, w.rightAt[0]};
        double at = w.first();
        bool any = true; // of the wall, after the last opening
        for (const Opening &o : w.openings) {
            if (any && o.from > at) {
                open.push_back(w.onRight(o.from));
                open.push_back(w.onLeft(o.from));
                out.push_back(open);
            }
            at = std::max(at, o.to);
            any = at < w.last();
            open = {w.onLeft(at), w.onRight(at)};
        }
        if (any) {
            open.insert(open.end(), {w.rightAt[1], w.q, w.leftAt[1]});
            out.push_back(open);
        }
        return out;
    }
};

// @impl 0f87-6b23-d30e-854b
/// An opening in a wall: plain, a door or a window.
class OpeningType : public FeatureType {
public:
    std::string name() const override { return "opening"; }
    std::vector<PropSpec> props() const override
    {
        return {{"width", PropKind::Number, "How wide it is"},
                {"kind", PropKind::Text, "What is in it",
                 {"opening", "door", "window"}},
                {"from", PropKind::Text,
                 "Which end of the wall its position is from",
                 {"start", "end"}},
                {"hinge", PropKind::Text, "Which side a door turns on",
                 {"start", "end"}},
                {"swing", PropKind::Text, "Which way a door opens",
                 {"left", "right"}}};
    }
    std::string description() const override
    {
        return "An opening in a wall: props.kind is opening, door or "
               "window, props.width wide, its position measured from the "
               "wall's start or end, props.from; a door's hinge is at its "
               "start or end and it swings left or right. Made by "
               "geometry.opening, with its sides";
    }
    Role role(const Feature &) const override { return Role::Geometry; }
    std::vector<ParamSpec> params(const Feature &) const override
    {
        return {{"position", ValueKind::Length}};
    }
    std::vector<std::pair<std::string, ValueKind>>
    valueProps(const Feature &) const override
    {
        return {{"width", ValueKind::Length}};
    }
    bool isPart(const Feature &) const override { return true; }
    void validate(const Feature &f, const Evaluator &ev) const override
    {
        expectRefs(f, 1, 1);
        if (f.refs[0].id == 0 || ev.feature(f.refs[0].id).type != "wall")
            badFeature(f, "is in a wall");
        const json width = f.props.value("width", json());
        if (!width.is_number() || !(width.get<double>() > 0) ||
            !std::isfinite(width.get<double>()))
            badFeature(f, "needs a positive width");
        auto oneOf = [&](const char *key,
                         const std::vector<std::string> &values) {
            const json v = f.props.value(key, json());
            if (!v.is_string() ||
                std::find(values.begin(), values.end(),
                          v.get<std::string>()) == values.end())
                badFeature(f, std::string("has no such ") + key);
        };
        oneOf("kind", {"opening", "door", "window"});
        oneOf("from", {"start", "end"});
        oneOf("hinge", {"start", "end"});
        oneOf("swing", {"left", "right"});
    }
    void complete(Feature &f, const Evaluator &ev) const override
    {
        const std::string kind = f.props.value("kind", "opening");
        const double mm = 1 / unitInMm(ev.document().unit());
        f.props["kind"] = kind;
        if (!f.props.contains("width"))
            f.props["width"] = (kind == "window" ? 1200 : 900) * mm;
        for (auto [key, value] :
             {std::pair{"from", "start"}, std::pair{"hinge", "start"},
              std::pair{"swing", "left"}})
            if (!f.props.contains(key))
                f.props[key] = value;
    }
    void transform(Feature &f, const Affine &m) const override
    {
        if (m.mirrors())
            f.props["swing"] =
                f.props.value("swing", "") == "left" ? "right" : "left";
    }
    /// Across the wall: from its right side to its left one.
    std::vector<std::vector<Vec2>>
    areas(const Feature &f, const Evaluator &ev) const override
    {
        const auto [w, o] = openingOf(ev, f.id);
        return {{w.onRight(o.from), w.onRight(o.to), w.onLeft(o.to),
                 w.onLeft(o.from)}};
    }
    std::vector<std::string> vertices(const Feature &) const override
    {
        return {"middle"};
    }
    Vec2 vertex(const Feature &f, const std::string &which,
                const Evaluator &ev) const override
    {
        if (which != "middle")
            return FeatureType::vertex(f, which, ev);
        const auto [w, o] = openingOf(ev, f.id);
        return (w.onLeft((o.from + o.to) / 2) +
                w.onRight((o.from + o.to) / 2)) * 0.5;
    }
    std::string problem(const Feature &f, const Evaluator &ev) const override
    {
        const auto [w, o] = openingOf(ev, f.id);
        return misfit(f, w, o, ev);
    }
    /// Why an opening, there yet or not, has no place in a wall; empty
    /// when it has.
    static std::string misfit(const Feature &f, const Wall &w,
                              const Opening &o, const Evaluator &ev)
    {
        const double near = 1e-6 * w.length;
        const std::string wall = ev.feature(w.id).name;
        if (o.to - o.from > w.last() - w.first() + near)
            return wall + " is too short for " + f.name;
        if (o.from < w.first() - near || o.to > w.last() + near)
            return f.name + " goes past the end of " + wall;
        for (const Opening &other : w.openings)
            if (other.id != o.id && other.from < o.to - near &&
                other.to > o.from + near)
                return f.name + " meets " + ev.feature(other.id).name;
        return {};
    }
    /// Along the wall, as far as its corners.
    bool drag(Feature &f, Vec2 by, const Evaluator &ev) const override
    {
        const auto [w, o] = openingOf(ev, f.id);
        place(f, w, (o.from + o.to) / 2 + by.dot(w.d));
        return true;
    }

    static std::pair<const Wall &, Opening> openingOf(const Evaluator &ev,
                                                      Id id)
    {
        const Wall &w = wallOf(ev, ev.feature(id).refs.at(0).id);
        for (const Opening &o : w.openings)
            if (o.id == id)
                return {w, o};
        throw Error("degenerate", "an opening is in a wall");
    }
    /// Puts the middle of an opening somewhere along a wall, or as near
    /// as it fits, measured from the end that is nearest.
    static void place(Feature &f, const Wall &w, double middle)
    {
        const double half = f.props.at("width").get<double>() / 2;
        const double least = w.first() + half, most = w.last() - half;
        middle = most < least ? (w.first() + w.last()) / 2
                              : std::clamp(middle, least, most);
        const bool end = middle > w.length / 2;
        f.props["from"] = end ? "end" : "start";
        f.params = {(end ? w.length - middle : middle) - half};
    }
};

/// The wall of a face: the one it is a part of, or its opening's.
Id wallOfFace(const Evaluator &ev, const Feature &face)
{
    const Feature &of = ev.feature(face.refs.at(0).id);
    return of.type == "opening" ? of.refs.at(0).id : of.id;
}

/// A face of a stretch of wall: a line along its axis, from where the
/// wall starts, or from the opening the face is a part of, to the next
/// opening or the end.
// @impl 0f87-6b22-88ef-7110
class FaceType : public FeatureType {
public:
    std::string name() const override { return "face"; }
    std::vector<PropSpec> props() const override
    {
        return {{"side", PropKind::Text, "Which face of the wall it is",
                 {"left", "right"}}};
    }
    std::string description() const override
    {
        return "A face of a wall, or of what is after one of its "
               "openings, usable as a line; made with them, props.side "
               "being left or right";
    }
    Role role(const Feature &) const override { return Role::Geometry; }
    std::vector<ParamSpec> params(const Feature &) const override
    {
        return {};
    }
    bool isPart(const Feature &) const override { return true; }
    void validate(const Feature &f, const Evaluator &ev) const override
    {
        expectRefs(f, 1, 1);
        const std::string of =
            f.refs[0].id == 0 ? "" : ev.feature(f.refs[0].id).type;
        if (of != "wall" && of != "opening")
            badFeature(f, "is one of a wall");
        if (!f.anonymous)
            badFeature(f, "is anonymous");
        const json side = f.props.value("side", json());
        if (side != "left" && side != "right")
            badFeature(f, "is the left or the right one");
    }
    // Its wall moves, not itself; a mirror turns left into right.
    void transform(Feature &f, const Affine &m) const override
    {
        if (m.mirrors())
            f.props["side"] =
                f.props.value("side", "") == "left" ? "right" : "left";
    }
    Shape shape(const Feature &) const override { return Shape::Line; }
    // @impl 0f87-6b29-6dfd-a4af
    /// The walls its own one meets, and the openings it is between.
    std::vector<Id> dependencies(const Feature &f,
                                 const Evaluator &ev) const override
    {
        const auto &walls = wallIndex(ev).walls;
        const auto it = walls.find(wallOfFace(ev, f));
        if (it == walls.end())
            return {};
        std::vector<Id> v = it->second.near;
        v.insert(v.end(), it->second.openings.begin(),
                 it->second.openings.end());
        return v;
    }
    Line line(const Feature &f, const Evaluator &ev) const override
    {
        const Wall &w = wallOf(ev, wallOfFace(ev, f));
        const bool left = f.props.value("side", "") == "left";
        // Where an opening takes its place, the whole face: always a
        // line, the same way.
        const auto [a, b] = stretch(w, f);
        const Vec2 whole[2] = {left ? w.leftAt[0] : w.rightAt[0],
                               left ? w.leftAt[1] : w.rightAt[1]};
        const double from = a ? *a : w.along(whole[0]);
        const double to = b ? *b : w.along(whole[1]);
        if (to - from <= 1e-9 * w.length)
            return {whole[0], whole[1]};
        auto at = [&](double t) { return left ? w.onLeft(t) : w.onRight(t); };
        return {a ? at(*a) : whole[0], b ? at(*b) : whole[1]};
    }
    /// The openings a face is between, where they are along the wall.
    static std::pair<std::optional<double>, std::optional<double>>
    stretch(const Wall &w, const Feature &f)
    {
        std::optional<double> from, to;
        bool after = f.refs[0].id == w.id;
        for (const Opening &o : w.openings) {
            if (after) {
                to = o.from;
                break;
            }
            if (o.id == f.refs[0].id) {
                from = o.to;
                after = true;
            }
        }
        return {from, to};
    }
    std::vector<std::string> vertices(const Feature &) const override
    {
        return {"start", "end", "middle"};
    }
    Vec2 vertex(const Feature &f, const std::string &which,
                const Evaluator &ev) const override
    {
        const Line l = line(f, ev);
        if (which == "start")
            return l.p;
        if (which == "end")
            return l.q;
        if (which == "middle")
            return (l.p + l.q) * 0.5;
        return FeatureType::vertex(f, which, ev);
    }
};

// @impl 0f87-6b23-d30e-854b
/// A side of an opening, across the wall: a line from its right face to
/// its left one.
class JambType : public FaceType {
public:
    std::string name() const override { return "jamb"; }
    std::vector<PropSpec> props() const override
    {
        return {{"side", PropKind::Text, "Which side of the opening it is",
                 {"start", "end"}}};
    }
    std::string description() const override
    {
        return "A side of an opening, usable as a line; made with the "
               "opening, props.side being start or end";
    }
    void validate(const Feature &f, const Evaluator &ev) const override
    {
        expectRefs(f, 1, 1);
        if (f.refs[0].id == 0 ||
            ev.feature(f.refs[0].id).type != "opening")
            badFeature(f, "is one of an opening");
        if (!f.anonymous)
            badFeature(f, "is anonymous");
        const json side = f.props.value("side", json());
        if (side != "start" && side != "end")
            badFeature(f, "is the start or the end one");
    }
    void transform(Feature &, const Affine &) const override {}
    Line line(const Feature &f, const Evaluator &ev) const override
    {
        const auto [w, o] = OpeningType::openingOf(ev, f.refs[0].id);
        const double t = f.props.value("side", "") == "start" ? o.from
                                                              : o.to;
        return {w.onRight(t), w.onLeft(t)};
    }
};

/// Adds an opening, with its sides and the faces after it.
Id addOpening(Document &doc, Feature opening)
{
    const Feature &wall = doc.get(opening.refs.at(0).id);
    opening.layer = wall.layer;
    opening.hidden = wall.hidden;
    const Id id = doc.add(opening);
    for (auto [type, side] :
         {std::pair{"jamb", "start"}, std::pair{"jamb", "end"},
          std::pair{"face", "left"}, std::pair{"face", "right"}}) {
        Feature part;
        part.type = type;
        part.anonymous = true;
        part.refs = {Ref{id, {}}};
        part.props = {{"side", side}};
        part.layer = opening.layer;
        part.hidden = opening.hidden;
        doc.add(part);
    }
    return id;
}

// @impl 0f87-6b23-d30e-854b
/// The opening a command asks for, with its place in its wall, not yet
/// in the document.
std::pair<Feature, Opening> askedOpening(const Document &doc, const json &p)
{
    const Id line = axisOf(doc, featureArg(doc, required(p, "wall")));
    const Feature *wall = wallOn(doc, line);
    if (!wall || !wall->active)
        throw Error("no-wall", "an opening is made in a wall");
    const json &at = required(p, "at");
    if (!at.is_array() || at.size() != 2)
        throw Error("bad-params", "a location is [x, y]");
    const Vec2 where{valueArg(at[0], ValueKind::Length, doc.unit()),
                     valueArg(at[1], ValueKind::Length, doc.unit())};
    Feature f;
    f.type = "opening";
    f.refs = {Ref{wall->id, {}}};
    for (const char *key : {"kind", "hinge", "swing"})
        if (p.contains(key))
            f.props[key] = p.at(key);
    if (p.contains("width"))
        f.props["width"] =
            valueArg(p.at("width"), ValueKind::Length, doc.unit());
    const Evaluator ev(doc);
    doc.typeOf(f).complete(f, ev);
    f.params = {0};
    doc.typeOf(f).validate(f, ev);
    const Wall &w = wallOf(ev, wall->id);
    OpeningType::place(f, w, w.along(where));
    // Door1, Window1: named for what it is.
    f.name = p.value("name", doc.uniqueName(f.props["kind"]));
    const double width = f.props["width"];
    const double from = f.props["from"] == "end"
                            ? w.length - f.params[0] - width
                            : f.params[0];
    return {f, {0, from, from + width}};
}

/// Where geometry.opening would make one, and whether it can.
json previewOpening(Session &s, const json &p)
{
    const Document &doc = s.document();
    const auto [f, o] = askedOpening(doc, p);
    const Evaluator ev(doc);
    const Wall &w = wallOf(ev, f.refs[0].id);
    json area = json::array();
    for (Vec2 at : {w.onRight(o.from), w.onRight(o.to), w.onLeft(o.to),
                    w.onLeft(o.from)})
        area.push_back({at.x, at.y});
    json out = {{"area", area}, {"from", f.props["from"]},
                {"position", f.params[0]}};
    if (std::string why = OpeningType::misfit(f, w, o, ev); !why.empty())
        out["problem"] = why;
    return out;
}

json makeOpening(Session &s, const json &p)
{
    Document &doc = s.document();
    const auto [f, o] = askedOpening(doc, p);
    {
        const Evaluator ev(doc);
        if (std::string why = OpeningType::misfit(
                f, wallOf(ev, f.refs[0].id), o, ev);
            !why.empty())
            throw Error("no-room", why);
    }
    const Id id = addOpening(doc, f);
    s.solve();
    const Feature &made = doc.get(id);
    return {{"id", idToString(id)}, {"name", made.name},
            {"wall", idToString(made.refs[0].id)},
            {"position", made.params[0]},
            {"from", made.props["from"]}};
}

// @impl 0f87-6b23-d30e-854b
/// Measures an opening's position from the other end of its wall: it
/// stays where it is.
json measureOpening(Session &s, const json &p)
{
    Document &doc = s.document();
    const Id id = featureArg(doc, required(p, "id"));
    Feature f = doc.get(id);
    if (f.type != "opening")
        throw Error("bad-params", f.name + " is not an opening");
    f.props["from"] = required(p, "from");
    {
        const Evaluator ev(doc);
        const auto [w, o] = OpeningType::openingOf(ev, id);
        f.params = {f.props["from"] == "end" ? w.length - o.to : o.from};
    }
    doc.replace(f);
    s.solve();
    return {{"id", idToString(id)}, {"position", doc.get(id).params[0]}};
}

/// Makes walls of lines, or changes those they already have.
// @impl 0f87-6b22-88ef-7110
json makeWalls(Session &s, const json &p)
{
    Document &doc = s.document();
    const json &ids = required(p, "ids");
    if (!ids.is_array() || ids.empty())
        throw Error("bad-params", "ids are an array of lines");
    Feature given;
    given.type = "wall";
    if (p.contains("width"))
        given.props["width"] =
            valueArg(p.at("width"), ValueKind::Length, doc.unit());
    if (p.contains("side"))
        given.props["side"] = p.at("side");
    json list = json::array();
    std::set<Id> done;
    for (const json &i : ids) {
        const Id line = axisOf(doc, featureArg(doc, i));
        if (!done.insert(line).second)
            continue;
        Id id = 0;
        if (const Feature *on = wallOn(doc, line); on && on->active) {
            Feature f = *on;
            f.props.update(given.props);
            doc.replace(f);
            id = f.id;
        } else {
            id = addWall(doc, line, given);
        }
        list.push_back({{"id", idToString(id)},
                        {"name", doc.get(id).name},
                        {"line", idToString(line)}});
    }
    s.solve();
    return {{"walls", list}};
}

} // namespace

Id axisOf(const Document &doc, Id id)
{
    for (const Feature *f = &doc.get(id);
         f->type == "face" || f->type == "wall" || f->type == "jamb" ||
         f->type == "opening";
         f = &doc.get(id))
        id = f->refs[0].id;
    return id;
}

const Feature *wallOn(const Document &doc, Id line)
{
    const Feature *found = nullptr;
    for (Id id : doc.dependents(line))
        if (const Feature &f = doc.get(id); f.type == "wall")
            if (!found || f.active)
                found = &f;
    return found;
}

Id addWall(Document &doc, Id line, const Feature &like)
{
    const Feature &axis = doc.get(line);
    Feature wall;
    wall.type = "wall";
    wall.refs = {Ref{line, {}}};
    wall.props = like.props;
    wall.style = like.style;
    wall.attributes = like.attributes;
    wall.layer = axis.layer;
    wall.hidden = axis.hidden;
    doc.typeOf(wall).complete(wall, Evaluator(doc));
    const Id id = doc.add(wall);
    for (const char *side : {"left", "right"}) {
        Feature face;
        face.type = "face";
        face.anonymous = true;
        face.refs = {Ref{id, {}}};
        face.props = {{"side", side}};
        face.layer = wall.layer;
        face.hidden = wall.hidden;
        doc.add(face);
    }
    return id;
}

// @impl 0f87-6b23-d30e-854b
void shareOpenings(Document &doc, Id wall, const std::vector<Id> &parts)
{
    // Worked out first: the wall is as it was until they leave it.
    std::vector<Feature> moved;
    {
        const Evaluator ev(doc);
        const Wall w = wallOf(ev, wall);
        for (const Opening &o : w.openings) {
            for (Id part : parts) {
                const Wall &to = wallOf(ev, part);
                const double a = w.along(to.p), b = w.along(to.q);
                const double near = 1e-9 * w.length;
                if (o.to <= a + near || o.from >= b - near)
                    continue;
                Feature f = doc.get(o.id);
                if (o.from < a - near || o.to > b + near)
                    throw Error("opening-there",
                                f.name + " is where the wall is cut");
                f.refs = {Ref{part, {}}};
                f.params = {f.props["from"] == "end" ? b - o.to
                                                     : o.from - a};
                moved.push_back(f);
            }
        }
    }
    for (const Feature &f : moved)
        doc.replace(f);
}

Id addOpeningLike(Document &doc, Id opening, Vec2 by)
{
    Feature f = doc.get(opening);
    const Evaluator ev(doc);
    const auto [w, o] = OpeningType::openingOf(ev, opening);
    // Beside the first one, on the side it is moved to; else where
    // there is room.
    const double width = o.to - o.from, middle = (o.from + o.to) / 2;
    const double side = by.dot(w.d) < 0 ? -1 : 1;
    const double step = std::max(std::abs(by.dot(w.d)), width * 1.5);
    f.id = 0;
    f.name = doc.uniqueName(f.props["kind"]);
    for (double s : {side, -side})
        for (double at = middle + s * step;
             at - width / 2 >= w.first() && at + width / 2 <= w.last();
             at += s * width / 2) {
            const bool free = std::none_of(
                w.openings.begin(), w.openings.end(), [&](const Opening &x) {
                    return x.from < at + width / 2 && x.to > at - width / 2;
                });
            if (!free)
                continue;
            OpeningType::place(f, w, at);
            return addOpening(doc, f);
        }
    throw Error("no-room", doc.get(w.id).name + " has no room for another " +
                               f.props["kind"].get<std::string>());
}

void registerWalls(Registry &registry)
{
    registry.addFeatureType(std::make_unique<WallType>());
    registry.addFeatureType(std::make_unique<FaceType>());
    registry.addFeatureType(std::make_unique<OpeningType>());
    registry.addFeatureType(std::make_unique<JambType>());
    // @impl 0f87-6b22-88ef-7110
    registry.addCommand(
        "geometry.wall",
        "Makes walls of lines: the lines stay, as their axes, with two faces "
        "on either side. Width is a length (200 mm by default); side is center "
        "(the default), left or right of the line, from its start to its end. "
        "A line that has a wall, or a wall, has it changed",
        arg::object({{"ids", arg::features("The lines, or their walls")},
                     {"width", arg::value("Their width")},
                     {"side", arg::oneOf({"center", "left", "right"},
                         "Where they are on their lines")}}, {"ids"}),
        Access::Edits, makeWalls);
    // @impl 0f87-6b23-d30e-854b
    const json opening =
        arg::object({{"wall", arg::feature(
                         "The wall, its line or one of its faces")},
                     {"at", arg::position("A place near its middle, [x, y]")},
                     {"kind", arg::oneOf({"opening", "door", "window"},
                         "What it is")},
                     {"width", arg::value(
                         "Its width; 900 mm by default, 1200 for a window")},
                     {"hinge", arg::oneOf({"start", "end"},
                         "A door's hinge: the side nearer the wall's start or "
                         "end")},
                     {"swing", arg::oneOf({"left", "right"},
                         "The side of the wall a door opens on")},
                     {"name", arg::text(
                         "Its name; its kind and a number by default")}},
                    {"wall", "at"});
    registry.addCommand(
        "geometry.openingAt",
        "Where geometry.opening, with the same parameters, would make an "
        "opening: the area it takes and, when it cannot be made there, the "
        "problem; nothing is changed",
        opening, Access::Reads, previewOpening);
    registry.addCommand(
        "geometry.opening",
        "Makes an opening in a wall (given by its id, its line's or a face's), "
        "its middle at the place of the wall nearest to at: kind is opening "
        "(the default), door or window; width a length (900 mm, 1200 for a "
        "window). It stays at its distance from the nearest end of the wall. A "
        "door's hinge is start or end, along the wall, and it swings to the "
        "left or the right of it",
        opening, Access::Adds, makeOpening);
    registry.addCommand(
        "geometry.measureOpening",
        "Measures an opening's position from the start or the end of its wall; "
        "the opening stays where it is",
        arg::object({{"id", arg::feature("The opening")},
                     {"from", arg::oneOf({"start", "end"},
                         "The end of its wall to measure from")}},
                    {"id", "from"}),
        Access::Edits, measureOpening);
}

} // namespace dp::basic
