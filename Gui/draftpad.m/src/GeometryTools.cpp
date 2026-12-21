// The tools that draw arcs and polylines, and the geometric operations:
// split, cut, relimit and symmetry. Each is a command of the core's
// API; the viewer only gathers its inputs from clicks.
#include "Viewer.h"

#include "Palette.h"
#include "Plane.h"

#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>
#include <numbers>

using json = nlohmann::json;

using plane::distance;

namespace {

constexpr double kDegrees = 180 / std::numbers::pi;

/// An angle in [0, 360).
double positive(double degrees)
{
    double a = std::fmod(degrees, 360);
    return a < 0 ? a + 360 : a;
}

/// The arc from s, along the tangent t, to e: its center, radius,
/// start angle and sweep (counterclockwise positive); none when s, t
/// and e are in a line.
struct WorldArc {
    QPointF center;
    double r, start, sweep;
};

std::optional<WorldArc> tangentArc(QPointF s, QPointF t, QPointF e)
{
    QPointF n(-t.y(), t.x());
    QPointF d = e - s;
    double denom = 2 * plane::dot(d, n);
    if (std::abs(denom) < 1e-12 * std::max(1.0, plane::dot(d, d)))
        return std::nullopt;
    double k = plane::dot(d, d) / denom;
    QPointF c = s + n * k;
    double a0 = std::atan2(s.y() - c.y(), s.x() - c.x()) * kDegrees;
    double a1 = std::atan2(e.y() - c.y(), e.x() - c.x()) * kDegrees;
    double sweep = k > 0 ? positive(a1 - a0) : -positive(a0 - a1);
    return WorldArc{c, std::abs(k), a0, sweep};
}

/// The direction of travel at the end of an arc.
QPointF endTangent(const WorldArc &a)
{
    double end = (a.start + a.sweep) / kDegrees;
    QPointF radial(std::cos(end), std::sin(end));
    QPointF t(-radial.y(), radial.x());
    return a.sweep > 0 ? t : -t;
}

} // namespace

void Viewer::resetOperation()
{
    poly_.clear();
    polyArcNext_ = false;
    polyDirection_.reset();
    target_.clear();
    cutter_.clear();
    at_.clear();
    opIds_.clear();
    opIdsDone_ = false;
}

// @impl 0f87-6b19-fc44-7cc4
bool Viewer::picksFeatures() const
{
    switch (tool_) {
    case Tool::Split:
        return target_.empty();
    case Tool::Cut:
        return true;
    case Tool::Relimit:
        return target_.empty() || cutter_.empty();
    case Tool::Symmetry:
    case Tool::Wall:
    case Tool::Opening:
    case Tool::Door:
    case Tool::Window:
        return true;
    default:
        return false;
    }
}

std::string Viewer::curveAt(QPointF screen)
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

// @impl 0f87-6b22-88ef-7110
std::string Viewer::wallLineAt(QPointF screen)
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

std::vector<std::string> Viewer::selectedForWalls() const
{
    std::vector<std::string> ids;
    for (const std::string &id : core_.selectedFeatures())
        if (const Shape *s = core_.shape(id);
            s && s->active && !s->infinite &&
            (s->kind == Shape::Kind::Line || s->isWall()))
            ids.push_back(id);
    return ids;
}

std::string Viewer::cutterAt(QPointF screen)
{
    look(screen);
    // A point first, where there is one.
    const Candidate &c = under_.candidates.front();
    if (c.kind == Candidate::Kind::Point && c.input.is_string())
        return c.input.get<std::string>();
    for (const std::string &id : under_.features)
        if (const Shape *s = core_.shape(id);
            s && s->id != target_ && s->kind != Shape::Kind::Guide &&
            s->kind != Shape::Kind::Other)
            return id;
    return std::string();
}

// @impl 0f87-6b19-fc44-7cc4
// An arc: its center, its start (the radius), then where it ends,
// counterclockwise.
void Viewer::clickArc(const Input &in)
{
    if (inputs_.size() < 2) {
        if (inputs_.size() == 1 &&
            distance(toScreen(inputs_[0].at), toScreen(in.at)) < 1) {
            emit prompt(tr("An arc has a radius"));
            return;
        }
        inputs_.push_back(in);
        updatePrompt();
        return;
    }
    QPointF c = inputs_[0].at;
    double r = distance(c, inputs_[1].at);
    QPointF toEnd = in.at - c;
    if (plane::length(toEnd) * view_.scale < 1) {
        emit prompt(tr("The end of an arc is away from its center"));
        return;
    }
    // A free end goes on the circle; a snapped one is kept on it by
    // the arc itself.
    QPointF end = c + plane::unit(toEnd) * r;
    json endValue = in.kind == Candidate::Kind::Free
                        ? json::array({end.x(), end.y()})
                        : in.value;
    auto made = core_.run("feature.create",
                          {{"type", "arc"},
                           {"refs", {inputs_[1].value, endValue}},
                           {"params", {c.x(), c.y()}}});
    // A center taken from the drawing stays there.
    if (made && inputs_[0].kind != Candidate::Kind::Free)
        core_.run("feature.create",
                  {{"type", "coincident"},
                   {"refs", {"center(" + (*made)["id"].get<std::string>() +
                                 ")",
                             inputs_[0].value}}});
    finish();
}

// @impl 0f87-6b19-fc44-7cc4
// A polyline: a click for each point, a double click on the last one
// or Enter to end, a click on the first point to close it. A press
// dragged makes the next element an arc: the first along the drag,
// the others tangent to the element before.
void Viewer::clickPolyline(const Input &in, bool drag, QPointF direction)
{
    if (inputs_.empty()) {
        inputs_.push_back(in);
        polyArcNext_ = drag;
        if (drag)
            polyDirection_ = direction;
        updatePrompt();
        return;
    }
    QPointF last = poly_.empty() ? inputs_[0].at : poly_.back().to.at;
    if (distance(toScreen(last), toScreen(in.at)) < 1)
        return; // the second click of a double click, or a slip
    if (!poly_.empty() &&
        distance(toScreen(inputs_[0].at), toScreen(in.at)) < 1) {
        runPolyline(true);
        return;
    }
    PolyElement e{in, polyArcNext_, std::nullopt};
    if (polyArcNext_ && poly_.empty())
        e.direction = polyDirection_;
    poly_.push_back(e);
    polyArcNext_ = drag;
    polyDirection_.reset();
    updatePrompt();
}

void Viewer::runPolyline(bool close)
{
    json elements = json::array();
    for (const PolyElement &e : poly_) {
        json j = {{"to", e.to.value}, {"arc", e.arc}};
        if (e.direction)
            j["direction"] = {e.direction->x(), e.direction->y()};
        elements.push_back(j);
    }
    core_.run("geometry.polyline", {{"start", inputs_[0].value},
                                    {"elements", elements},
                                    {"close", close}});
    poly_.clear();
    finish();
}

void Viewer::complete()
{
    switch (tool_) {
    case Tool::Polyline:
        if (poly_.empty())
            setTool(Tool::Select);
        else
            runPolyline(false);
        return;
    case Tool::Split: {
        if (target_.empty() || at_.empty()) {
            setTool(Tool::Select);
            return;
        }
        json at = json::array();
        for (QPointF p : at_)
            at.push_back({p.x(), p.y()});
        core_.run("geometry.split", {{"id", target_}, {"at", at}});
        finish();
        return;
    }
    case Tool::Symmetry:
        if (!opIds_.empty()) {
            opIdsDone_ = true;
            updatePrompt();
            update();
        }
        return;
    default:
        return;
    }
}

// @impl 0f87-6b19-fc44-7cc4
void Viewer::clickOperation(QPointF screen)
{
    switch (tool_) {
    case Tool::Wall:
        if (const std::string id = wallLineAt(screen); !id.empty()) {
            makeWalls({id});
            finish();
        } else {
            emit prompt(tr("Wall: click a line"));
        }
        break;
    // @impl 0f87-6b23-d30e-854b
    case Tool::Opening:
    case Tool::Door:
    case Tool::Window:
        if (const json asked = openingAsked(screen, shift_);
            asked.is_null()) {
            emit prompt(tr("Click a wall: Wall makes walls of lines"));
        } else if (core_.run("geometry.opening", asked)) {
            finish();
        }
        break;
    case Tool::Split:
        // The line or circle, then where to cut it.
        if (target_.empty()) {
            target_ = curveAt(screen);
            if (target_.empty())
                emit prompt(tr("Split: click a line, circle or arc"));
            else
                updatePrompt();
        } else {
            at_.push_back(inputAt(screen, false).at);
            updatePrompt();
        }
        break;
    case Tool::Cut:
    case Tool::Relimit:
        // The line or circle, then what cuts it; for relimit, then the
        // part to keep.
        if (target_.empty()) {
            target_ = curveAt(screen);
        } else if (cutter_.empty()) {
            cutter_ = cutterAt(screen);
            if (!cutter_.empty() && tool_ == Tool::Cut) {
                core_.run("geometry.cut",
                          {{"id", target_}, {"cutter", cutter_}});
                finish();
                return;
            }
        } else {
            QPointF keep = toWorld(screen);
            core_.run("geometry.relimit", {{"id", target_},
                                           {"cutter", cutter_},
                                           {"keep", {keep.x(), keep.y()}}});
            finish();
            return;
        }
        updatePrompt();
        break;
    case Tool::Symmetry: {
        if (!opIdsDone_) {
            // The features to copy, one click each.
            std::string id = featureAt(screen);
            const Shape *s = core_.shape(id);
            if (!s || Core::isFrame(id))
                return;
            auto it = std::find(opIds_.begin(), opIds_.end(), id);
            if (it == opIds_.end())
                opIds_.push_back(id);
            else
                opIds_.erase(it);
            updatePrompt();
            update();
            return;
        }
        // Then the axis, a line, or the center, a point.
        json about;
        if (std::string f = frameAt(screen); !f.empty()) {
            about = Core::refOf(f);
        } else {
            std::string id = cutterAt(screen);
            const Shape *s = core_.shape(id);
            if (!s || (s->kind != Shape::Kind::Line &&
                       s->kind != Shape::Kind::Point)) {
                emit prompt(tr("Symmetry: click a line or a point"));
                return;
            }
            about = id;
        }
        json ids = json::array();
        for (const std::string &id : opIds_)
            ids.push_back(id);
        if (auto r = core_.run("geometry.symmetry",
                               {{"ids", ids},
                                {"about", about},
                                {"constrained", keepSymmetric_}})) {
            std::vector<std::string> made;
            for (const json &f : (*r)["created"])
                if (f.is_object() && f.contains("id"))
                    made.push_back(f["id"]);
            core_.setSelection(made);
        }
        finish();
        return;
    }
    default:
        break;
    }
}

void Viewer::drawWorldArc(QPainter &p, QPointF center, double r,
                          double start, double sweep)
{
    QPointF c = toScreen(center);
    double rs = r * view_.scale;
    QRectF box(c.x() - rs, c.y() - rs, 2 * rs, 2 * rs);
    QPainterPath path;
    path.arcMoveTo(box, start);
    path.arcTo(box, start, sweep);
    p.drawPath(path);
}

void Viewer::drawToolPreview(QPainter &p)
{
    p.setPen(QPen(palette::hover, 1.2, Qt::DashLine));
    p.setBrush(Qt::NoBrush);
    QPointF mouse = preview_ ? preview_->at : toWorld(mouse_);
    if (tool_ == Tool::Arc && !inputs_.empty()) {
        QPointF c = inputs_[0].at;
        if (inputs_.size() == 1) {
            p.drawLine(toScreen(c), toScreen(mouse));
        } else {
            double r = distance(c, inputs_[1].at);
            double a0 = std::atan2(inputs_[1].at.y() - c.y(),
                                   inputs_[1].at.x() - c.x()) *
                        kDegrees;
            double a1 = std::atan2(mouse.y() - c.y(), mouse.x() - c.x()) *
                        kDegrees;
            drawWorldArc(p, c, r, a0, positive(a1 - a0));
        }
    } else if (tool_ == Tool::Polyline && !inputs_.empty()) {
        // What is drawn so far, then the next element to the mouse.
        QPointF at = inputs_[0].at;
        std::optional<QPointF> tangent;
        auto element = [&](QPointF to, bool arc,
                           std::optional<QPointF> direction) {
            std::optional<QPointF> t =
                direction ? std::optional(plane::unit(*direction))
                          : tangent;
            if (arc && t) {
                if (auto a = tangentArc(at, *t, to)) {
                    drawWorldArc(p, a->center, a->r, a->start, a->sweep);
                    tangent = endTangent(*a);
                    at = to;
                    return;
                }
            }
            p.drawLine(toScreen(at), toScreen(to));
            if (distance(at, to) > 0)
                tangent = plane::unit(to - at);
            at = to;
        };
        for (const PolyElement &e : poly_)
            element(e.to.at, e.arc, e.direction);
        element(mouse, polyArcNext_,
                poly_.empty() ? polyDirection_ : std::nullopt);
    } else if (tool_ == Tool::Split) {
        for (QPointF w : at_) {
            QPointF c = toScreen(w);
            p.drawLine(c + QPointF(-5, -5), c + QPointF(5, 5));
            p.drawLine(c + QPointF(-5, 5), c + QPointF(5, -5));
        }
    }
}
