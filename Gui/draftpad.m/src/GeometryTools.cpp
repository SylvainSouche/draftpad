// The tools that draw arcs and polylines, and the operations: split, cut,
// relimit, symmetry, walls and openings. Each is a command of the core's
// API; the controller only gathers its inputs from clicks.
#include "ToolController.h"

#include "Graphics.h"
#include "Plane.h"

#include <algorithm>
#include <cmath>

using json = nlohmann::json;

using plane::distance;

// @impl 0f87-6b19-fc44-7cc4
bool ToolController::picksFeatures() const
{
    switch (now_.tool) {
    case Tool::Split:
        return now_.target.empty();
    case Tool::Cut:
        return true;
    case Tool::Relimit:
        return now_.target.empty() || now_.cutter.empty();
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

std::vector<std::string> ToolController::selectedForWalls() const
{
    std::vector<std::string> ids;
    for (const std::string &id : core_.selectedFeatures())
        if (const Shape *s = core_.shape(id);
            s && s->active && !s->infinite &&
            (s->kind == Shape::Kind::Line || s->isWall()))
            ids.push_back(id);
    return ids;
}

// @impl 0f87-6b19-fc44-7cc4
// An arc: its center, its start (the radius), then where it ends,
// counterclockwise.
void ToolController::clickArc(const ToolInput &in)
{
    if (now_.inputs.size() < 2) {
        if (now_.inputs.size() == 1 &&
            distance(port_.toScreen(now_.inputs[0].at),
                     port_.toScreen(in.at)) < 1) {
            emit prompt(tr("An arc has a radius"));
            return;
        }
        now_.inputs.push_back(in);
        updatePrompt();
        return;
    }
    QPointF c = now_.inputs[0].at;
    double r = distance(c, now_.inputs[1].at);
    QPointF toEnd = in.at - c;
    if (plane::length(toEnd) * port_.scale() < 1) {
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
                           {"refs", {now_.inputs[1].value, endValue}},
                           {"params", {c.x(), c.y()}}});
    // A center taken from the drawing stays there.
    if (made && now_.inputs[0].kind != Candidate::Kind::Free)
        core_.run("feature.create",
                  {{"type", "coincident"},
                   {"refs", {"center(" + (*made)["id"].get<std::string>() +
                                 ")",
                             now_.inputs[0].value}}});
    finish();
}

// @impl 0f87-6b19-fc44-7cc4
// A polyline: a click for each point, a double click on the last one
// or Enter to end, a click on the first point to close it. A press
// dragged makes the next element an arc: the first along the drag,
// the others tangent to the element before.
void ToolController::clickPolyline(const ToolInput &in, bool drag,
                                   QPointF direction)
{
    if (now_.inputs.empty()) {
        now_.inputs.push_back(in);
        now_.polyArcNext = drag;
        if (drag)
            now_.polyDirection = direction;
        updatePrompt();
        return;
    }
    const QPointF last =
        now_.poly.empty() ? now_.inputs[0].at : now_.poly.back().to.at;
    if (distance(port_.toScreen(last), port_.toScreen(in.at)) < 1)
        return; // the second click of a double click, or a slip
    if (!now_.poly.empty() &&
        distance(port_.toScreen(now_.inputs[0].at),
                 port_.toScreen(in.at)) < 1) {
        runPolyline(true);
        return;
    }
    PolyElement e{in, now_.polyArcNext, std::nullopt};
    if (now_.polyArcNext && now_.poly.empty())
        e.direction = now_.polyDirection;
    now_.poly.push_back(e);
    now_.polyArcNext = drag;
    now_.polyDirection.reset();
    updatePrompt();
}

void ToolController::runPolyline(bool close)
{
    json elements = json::array();
    for (const PolyElement &e : now_.poly) {
        json j = {{"to", e.to.value}, {"arc", e.arc}};
        if (e.direction)
            j["direction"] = {e.direction->x(), e.direction->y()};
        elements.push_back(j);
    }
    core_.run("geometry.polyline", {{"start", now_.inputs[0].value},
                                    {"elements", elements},
                                    {"close", close}});
    now_.poly.clear();
    finish();
}

void ToolController::complete()
{
    switch (now_.tool) {
    case Tool::Polyline:
        if (now_.poly.empty())
            setTool(Tool::Select);
        else
            runPolyline(false);
        return;
    case Tool::Split:
        if (now_.target.empty() || now_.cuts.empty())
            setTool(Tool::Select);
        else
            runSplit();
        return;
    case Tool::Symmetry:
        if (now_.opIds.empty())
            return;
        opIdsDone_ = true;
        updatePrompt();
        emit changed();
        return;
    default:
        return;
    }
}

// @impl 0f87-6b19-fc44-7cc4
void ToolController::clickOperation(QPointF screen)
{
    switch (now_.tool) {
    case Tool::Wall:
        clickWall(screen);
        return;
    case Tool::Opening:
    case Tool::Door:
    case Tool::Window:
        clickOpening(screen);
        return;
    case Tool::Split:
        clickSplit(screen);
        return;
    case Tool::Cut:
    case Tool::Relimit:
        clickCut(screen);
        return;
    case Tool::Symmetry:
        clickSymmetry(screen);
        return;
    default:
        return;
    }
}

void ToolController::clickSplit(QPointF screen)
{
    // The line or circle, then where to cut it.
    if (now_.target.empty())
        now_.target = curveAt(screen);
    else
        now_.cuts.push_back(inputAt(screen, false).at);
    updatePrompt();
}

void ToolController::runSplit()
{
    json at = json::array();
    for (QPointF p : now_.cuts)
        at.push_back({p.x(), p.y()});
    core_.run("geometry.split", {{"id", now_.target}, {"at", at}});
    finish();
}

void ToolController::clickCut(QPointF screen)
{
    // The line or circle, then what cuts it; for relimit, then the part
    // to keep.
    if (now_.target.empty()) {
        now_.target = curveAt(screen);
    } else if (now_.cutter.empty()) {
        now_.cutter = cutterAt(screen);
        if (!now_.cutter.empty() && now_.tool == Tool::Cut) {
            core_.run("geometry.cut",
                      {{"id", now_.target}, {"cutter", now_.cutter}});
            finish();
            return;
        }
    } else {
        const QPointF keep = port_.toWorld(screen);
        core_.run("geometry.relimit", {{"id", now_.target},
                                       {"cutter", now_.cutter},
                                       {"keep", {keep.x(), keep.y()}}});
        finish();
        return;
    }
    updatePrompt();
}

void ToolController::clickSymmetry(QPointF screen)
{
    if (!opIdsDone_) {
        // The features to copy, one click each.
        const std::string id = featureAt(screen);
        if (!core_.shape(id) || Core::isFrame(id))
            return;
        const auto it = std::find(now_.opIds.begin(), now_.opIds.end(), id);
        if (it == now_.opIds.end())
            now_.opIds.push_back(id);
        else
            now_.opIds.erase(it);
        updatePrompt();
        emit changed();
        return;
    }
    // Then the axis, a line, or the center, a point.
    if (const std::string f = frameAt(screen); !f.empty()) {
        runSymmetry(Core::refOf(f));
        return;
    }
    const Shape *s = core_.shape(cutterAt(screen));
    if (s && (s->kind == Shape::Kind::Line || s->kind == Shape::Kind::Point))
        runSymmetry(s->id);
    else
        emit prompt(tr("Symmetry: click a line or a point"));
}

void ToolController::runSymmetry(const json &about)
{
    if (const auto r = core_.run("geometry.symmetry",
                                 {{"ids", now_.opIds},
                                  {"about", about},
                                  {"constrained", keepSymmetric_}})) {
        std::vector<std::string> made;
        for (const json &f : r->at("created"))
            if (f.is_object() && f.contains("id"))
                made.push_back(f["id"]);
        core_.setSelection(made);
    }
    finish();
}

// @impl 0f87-6b22-88ef-7110
void ToolController::clickWall(QPointF screen)
{
    const std::string id = wallLineAt(screen);
    if (id.empty()) {
        emit prompt(tr("Wall: click a line"));
        return;
    }
    makeWalls({id});
    finish();
}

void ToolController::makeWalls(const std::vector<std::string> &ids)
{
    core_.run("geometry.wall", {{"ids", ids},
                                {"width", wall_.width.toStdString()},
                                {"side", wall_.side.toStdString()}});
}

// @impl 0f87-6b23-d30e-854b
std::string ToolController::openingKind() const
{
    switch (now_.tool) {
    case Tool::Opening:
    case Tool::Door:
    case Tool::Window:
        return toolName(now_.tool);
    default:
        return {};
    }
}

void ToolController::clickOpening(QPointF screen)
{
    const json asked = openingAt(screen, shift_);
    if (asked.is_null())
        emit prompt(tr("Click a wall: Wall makes walls of lines"));
    else if (core_.run("geometry.opening", asked))
        finish();
}

json ToolController::openingAsked() const
{
    return openingAt(now_.mouse, shift_);
}

json ToolController::openingAt(QPointF screen, bool flip) const
{
    const QPointF at = port_.toWorld(screen);
    const Under under = core_.under(at, marks::kPick / port_.scale());
    for (const std::string &id : under.features) {
        // The wall under the mouse, by any part of it.
        const Shape *s = core_.shape(id);
        if (!s || !core_.onActiveTab(*s))
            continue;
        if (!s->owner.empty())
            s = core_.shape(s->owner);
        if (s && s->isOpening())
            s = core_.shape(s->owner);
        const Shape *line = s;
        if (s && s->isWall())
            line = core_.shape(s->data["refs"][0].get<std::string>());
        if (!line || !line->axis)
            continue;
        // A door swings to the side the mouse is on.
        const QPointF d = line->b - line->a, m = at - line->a;
        const bool left = d.x() * m.y() - d.y() * m.x() >= 0;
        return {{"wall", line->id},
                {"at", {at.x(), at.y()}},
                {"kind", openingKind()},
                {"width", openingWidth_.toStdString()},
                {"hinge", flip ? "end" : "start"},
                {"swing", left ? "left" : "right"}};
    }
    return {};
}
