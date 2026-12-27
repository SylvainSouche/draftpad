// The commands of input: what a click can take, where it lands.
#include "CoreCommands.h"
#include "Candidates.h"

#include <dp/CommandArgs.h>
#include <dp/Document.h>
#include <dp/Error.h>
#include <dp/Registry.h>
#include <dp/Schema.h>
#include <dp/Session.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace dp {

namespace arg = schema;

namespace {

/// input.setQuantization
json setQuantization(Session &s, const json &p)
{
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
}

/// input.candidates
json candidates(Session &s, const json &p)
{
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
}

/// input.snap
json snap(Session &s, const json &p)
{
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
}

} // namespace

// @impl 0f87-6b19-9fbe-07b0
/// Input quantization: the GUI asks the core where a shift-held input
/// lands, so that the snap rules live in one place. Nothing is kept.
void addInputCommands(Registry &r)
{
    r.addCommand(
        "input.setQuantization",
        "Sets the quantization of input: step, the base unit (a length, \"5 "
        "mm\" or in the drawing unit; 0 for one drawing unit), and angle, the "
        "base angle in degrees (45 by default)",
        arg::object({{"step", arg::value("The base unit")},
                     {"angle", arg::value("The base angle")}}),
        Access::State, setQuantization);
    r.addCommand(
        "input.candidates",
        "What a point input can be at a position, within tolerance (in the "
        "drawing unit): an existing point, a vertex, the crossing of two "
        "curves (0 degrees of freedom), a point on a curve (1), or a free "
        "point (2); fewest degrees of freedom first, then nearest. Each gives "
        "the input to pass on, and anchors to make a named point there. Also "
        "the features under the position, nearest first. Only what the view "
        "shows is offered: by default the shown world, visible layers and "
        "other tabs' geometry; hidden: the hidden world; allLayers: hidden "
        "layers too; otherTabs: false, the active tab only",
        arg::object({{"at", arg::position("The position, [x, y]")},
                     {"tolerance", arg::value("How far from it to look")},
                     {"hidden", arg::flag(
                         "Whether the hidden world is the one shown")},
                     {"allLayers", arg::flag(
                         "Whether hidden layers count too")},
                     {"otherTabs", arg::flag(
                         "Whether other tabs' geometry counts too; true by "
                         "default")}}, {"at"}),
        Access::Reads, candidates);
    r.addCommand(
        "input.snap",
        "Where a quantized input lands: at rounded to the grid of the base "
        "unit; or, from a previous point, along the nearest multiple of the "
        "base angle at a rounded length or where it crosses a grid line, or at "
        "a grid point, whichever is nearest (along tells which); with on, a "
        "curve: where that direction meets it (on: true), else as without",
        arg::object({{"at", arg::position("The position, [x, y]")},
                     {"from", arg::position("The previous point, [x, y]")},
                     {"on", arg::input("The curve to land on")}}, {"at"}),
        Access::Reads, snap);
}

} // namespace dp
