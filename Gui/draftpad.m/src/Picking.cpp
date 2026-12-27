// What is at a place of the screen: the features a click takes, and the
// point input it gives.
#include "ToolController.h"

#include "Graphics.h"
#include "Plane.h"

#include <QLineF>

#include <algorithm>
#include <cmath>
#include <numbers>

using json = nlohmann::json;

using plane::distanceToSegment;

// @impl 0f87-6b19-b088-ecd0
void ToolController::look(QPointF screen)
{
    under_ = core_.under(port_.toWorld(screen), marks::kPick / port_.scale());
}

std::optional<QPointF> ToolController::snap(const json &params) const
{
    // The core decides where a quantized input lands.
    const auto r = core_.run("input.snap", params);
    if (!r)
        return std::nullopt;
    const json &at = r->at("at");
    return QPointF(at[0].get<double>(), at[1].get<double>());
}

// @impl 0f87-6b19-b088-ecd0
ToolInput ToolController::inputAt(QPointF s, bool quantize)
{
    look(s);
    // By default, the candidate with the fewest degrees of freedom.
    const Candidate &c = under_.candidates.front();
    // The point a line or a polyline's next element starts from.
    std::optional<QPointF> start;
    if (now_.tool == Tool::Polyline && !now_.poly.empty())
        start = now_.poly.back().to.at;
    else if ((now_.tool == Tool::Line || now_.tool == Tool::Polyline) &&
             !now_.inputs.empty())
        start = now_.inputs[0].at;
    // @impl 0f87-6b1f-f1df-5886
    // On a curve, the quantized direction is kept: the end goes where
    // it meets the curve; if it does not, the curve is let go.
    const bool along = quantize && start;
    if (along && c.kind == Candidate::Kind::On) {
        const auto r = core_.run("input.snap",
                                 {{"at", {c.at.x(), c.at.y()}},
                                  {"from", {start->x(), start->y()}},
                                  {"on", c.input["on"]}});
        if (r && r->value("on", false)) {
            const json &at = r->at("at");
            return {{at[0].get<double>(), at[1].get<double>()},
                    {{"on", c.input["on"]}, {"at", at}},
                    c.kind,
                    c.anchors};
        }
    } else if (c.kind != Candidate::Kind::Free) {
        return {c.at, c.input, c.kind, c.anchors};
    }
    QPointF w = c.at;
    if (quantize) {
        json p = {{"at", {w.x(), w.y()}}};
        if (start)
            p["from"] = {start->x(), start->y()};
        w = snap(p).value_or(w);
    }
    return {w, json::array({w.x(), w.y()})};
}

void ToolController::select(QPointF screen, bool toggle)
{
    std::string id = featureAt(screen);
    std::vector<std::string> sel = toggle ? core_.selection()
                                          : std::vector<std::string>{};
    if (!id.empty()) {
        auto it = std::find(sel.begin(), sel.end(), id);
        if (it != sel.end())
            sel.erase(it);
        else
            sel.push_back(id);
    }
    core_.setSelection(sel);
}

std::string ToolController::featureAt(QPointF screen)
{
    // Notes first: they are drawn over the geometry; then the frame.
    if (noteAt)
        if (const std::string id = noteAt(screen); !id.empty())
            return id;
    if (std::string id = frameAt(screen); !id.empty())
        return id;
    // @impl 0f87-6b19-fa5e-d130
    // On the canvas, what is selected is on the active tab; another
    // tab's geometry is there for the tools, and in the tree.
    look(screen);
    const bool whole =
        !picker && (now_.tool == Tool::Select || now_.tool == Tool::Symmetry);
    auto here = [this](const std::string &id) {
        const Shape *s = core_.shape(id);
        return s && core_.onActiveTab(*s) ? s : nullptr;
    };
    for (const std::string &id : under_.features) {
        const Shape *s = here(id);
        if (!s)
            continue;
        // @impl 0f87-6b22-88ef-7110
        // A face is for the tools that take a line; what is selected
        // or copied is its wall.
        if (s->face && whole)
            return s->owner;
        // @impl 0f87-6b23-d30e-854b
        // In an opening, the opening, not its wall's line.
        if (s->axis && whole)
            for (const std::string &other : under_.features)
                if (const Shape *o = here(other); o && o->isOpening())
                    return other;
        return id;
    }
    return whole ? doorAt(screen) : std::string();
}

std::string ToolController::doorAt(QPointF screen) const
{
    for (const Shape &s : core_.shapes()) {
        if (!s.isOpening() || !s.active || !core_.onActiveTab(s) ||
            !core_.shown(s))
            continue;
        for (const QPolygonF &line : walls::symbol(s))
            for (qsizetype i = 1; i < line.size(); ++i)
                if (distanceToSegment(screen, port_.toScreen(line[i - 1]),
                                      port_.toScreen(line[i])) <=
                    marks::kPick)
                    return s.id;
    }
    return std::string();
}

// @impl 0f87-6b19-e83a-3cd4
std::string ToolController::frameAt(QPointF s) const
{
    // The overlay, then the origin reference on the drawing: its point,
    // then its arms.
    if (std::string axis = axisAt(s); !axis.empty())
        return "frame:" + axis;
    QPointF o = port_.toScreen({0, 0});
    if (plane::distance(s, o) < 6)
        return "frame:origin";
    if (distanceToSegment(s, o, o + QPointF(marks::kOriginArm, 0)) < 4)
        return "frame:x-axis";
    if (distanceToSegment(s, o, o - QPointF(0, marks::kOriginArm)) < 4)
        return "frame:y-axis";
    return std::string();
}

std::string ToolController::axisAt(QPointF s) const
{
    const QPointF o = marks::axisOrigin(port_.size().height());
    if (distanceToSegment(s, o, o + QPointF(marks::kAxisArm, 0)) < 5)
        return "x-axis";
    if (distanceToSegment(s, o, o - QPointF(0, marks::kAxisArm)) < 5)
        return "y-axis";
    return std::string();
}

// @impl 0f87-6b19-dcd4-8dc3
QPointF ToolController::leaderAt(QPointF screen) const
{
    const QPointF w = port_.toWorld(screen);
    if (!shift_)
        return w;
    return snap({{"at", {w.x(), w.y()}}}).value_or(w);
}

std::string ToolController::curveAt(QPointF screen)
{
    look(screen);
    for (const std::string &id : under_.features)
        if (const Shape *s = core_.shape(id);
            s && core_.onActiveTab(*s) &&
            (s->kind == Shape::Kind::Line ||
             s->kind == Shape::Kind::Circle || s->kind == Shape::Kind::Arc))
            return id;
    return std::string();
}

std::string ToolController::cutterAt(QPointF screen)
{
    look(screen);
    // A point first, where there is one.
    const Candidate &c = under_.candidates.front();
    if (c.kind == Candidate::Kind::Point && c.input.is_string())
        return c.input.get<std::string>();
    for (const std::string &id : under_.features)
        if (const Shape *s = core_.shape(id);
            s && s->id != now_.target && s->kind != Shape::Kind::Guide &&
            s->kind != Shape::Kind::Other)
            return id;
    return std::string();
}

// @impl 0f87-6b22-88ef-7110
std::string ToolController::wallLineAt(QPointF screen)
{
    look(screen);
    for (const std::string &id : under_.features)
        if (const Shape *s = core_.shape(id);
            s && core_.onActiveTab(*s) && !s->infinite &&
            (s->kind == Shape::Kind::Line || s->isWall() || s->isOpening())) {
            // By a part of it: the wall, also for an opening's side.
            while (s && !s->owner.empty())
                s = core_.shape(s->owner);
            return s ? s->id : id;
        }
    return std::string();
}

// --- the selection box -----------------------------------------------

namespace {

/// A shape as a polyline on the screen; empty for what is selected by a
/// click only: guides, infinite lines, constraints and annotations.
std::vector<QPointF> outline(const Shape &s, const ViewPort &port)
{
    std::vector<QPointF> points;
    auto arc = [&](double from, double sweep) {
        const int n = std::max(8, int(std::abs(sweep) / 5));
        for (int i = 0; i <= n; ++i) {
            const double t = (from + sweep * i / n) * std::numbers::pi / 180;
            points.push_back(port.toScreen(
                s.a + s.radius * QPointF(std::cos(t), std::sin(t))));
        }
    };
    switch (s.kind) {
    case Shape::Kind::Point:
        points = {port.toScreen(s.a)};
        break;
    case Shape::Kind::Line:
        if (!s.infinite)
            points = {port.toScreen(s.a), port.toScreen(s.b)};
        break;
    case Shape::Kind::Circle:
        arc(0, 360);
        break;
    case Shape::Kind::Arc:
        arc(s.start, s.sweep);
        break;
    case Shape::Kind::Other:
        // A wall's, or an opening's; whole, whatever is in it.
        for (const QPolygonF &a : s.areas)
            for (qsizetype i = 0; i <= a.size() && !a.isEmpty(); ++i)
                points.push_back(port.toScreen(a[i % a.size()]));
        break;
    case Shape::Kind::Guide:
        break;
    }
    return points;
}

/// Whether a polyline is in a box, wholly or not.
bool touches(const QRectF &box, const std::vector<QPointF> &points)
{
    for (const QPointF &q : points)
        if (box.contains(q))
            return true;
    const QLineF sides[] = {{box.topLeft(), box.topRight()},
                            {box.topRight(), box.bottomRight()},
                            {box.bottomRight(), box.bottomLeft()},
                            {box.bottomLeft(), box.topLeft()}};
    for (std::size_t i = 1; i < points.size(); ++i)
        for (const QLineF &side : sides)
            if (QLineF(points[i - 1], points[i]).intersects(side, nullptr) ==
                QLineF::BoundedIntersection)
                return true;
    return false;
}

} // namespace

// @impl 0f87-6b1a-4f8d-740f
void ToolController::selectBox(QPointF from, QPointF to, bool add)
{
    const QRectF box = QRectF(from, to).normalized();
    const bool window = to.x() >= from.x();
    auto inside = [&box](const QPointF &q) { return box.contains(q); };
    std::vector<std::string> sel;
    if (add)
        sel = core_.selection();
    for (const Shape &s : core_.shapes()) {
        if (!core_.shown(s) || !core_.onActiveTab(s) || s.face)
            continue;
        const std::vector<QPointF> points = outline(s, port_);
        const bool in =
            !points.empty() &&
            (window ? std::all_of(points.begin(), points.end(), inside)
                    : touches(box, points));
        if (in && std::find(sel.begin(), sel.end(), s.id) == sel.end())
            sel.push_back(s.id);
    }
    core_.setSelection(sel);
}
