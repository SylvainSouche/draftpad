// What the viewer draws of the active tool: what it would make, and
// where a click would snap.
#include "Viewer.h"

#include "Graphics.h"
#include "Palette.h"
#include "Plane.h"

#include <QPainter>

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

void Viewer::drawToolPreview(QPainter &p)
{
    // Dashed, in blue: what is taken so far, to where the mouse is.
    const ToolState &t = now();
    p.setPen(QPen(palette::hover, 1.2, Qt::DashLine));
    p.setBrush(Qt::NoBrush);
    const QPointF mouse =
        t.preview ? t.preview->at : port().toWorld(t.mouse);
    if (t.tool == Tool::Split)
        for (QPointF w : t.cuts)
            graphics::drawCross(p, port().toScreen(w), 5);
    if (t.inputs.empty())
        return;
    const QPointF a = port().toScreen(t.inputs[0].at);
    const QPointF b = port().toScreen(mouse);
    if (t.tool == Tool::Line && t.preview) {
        p.drawLine(a, b);
    } else if (t.tool == Tool::Circle && t.preview) {
        const double r = distance(a, b);
        p.drawEllipse(a, r, r);
    } else if (t.tool == Tool::Arc) {
        drawArcPreview(p, mouse);
    } else if (t.tool == Tool::Polyline) {
        drawPolylinePreview(p, mouse);
    }
}

void Viewer::drawArcPreview(QPainter &p, QPointF mouse)
{
    const std::vector<ToolInput> &in = now().inputs;
    const QPointF c = in[0].at;
    if (in.size() == 1) {
        p.drawLine(port().toScreen(c), port().toScreen(mouse));
        return;
    }
    auto angle = [c](QPointF at) {
        return std::atan2(at.y() - c.y(), at.x() - c.x()) * kDegrees;
    };
    const double start = angle(in[1].at);
    drawWorldArc(p, c, distance(c, in[1].at), start,
                 positive(angle(mouse) - start));
}

void Viewer::drawPolylinePreview(QPainter &p, QPointF mouse)
{
    // What is drawn so far, then the next element to the mouse.
    const ToolState &s = now();
    QPointF at = s.inputs[0].at;
    std::optional<QPointF> tangent;
    auto element = [&](QPointF to, bool arc,
                       std::optional<QPointF> direction) {
        if (direction)
            tangent = plane::unit(*direction);
        const std::optional<WorldArc> a =
            arc && tangent ? tangentArc(at, *tangent, to) : std::nullopt;
        if (a) {
            drawWorldArc(p, a->center, a->r, a->start, a->sweep);
            tangent = endTangent(*a);
        } else {
            p.drawLine(port().toScreen(at), port().toScreen(to));
            if (distance(at, to) > 0)
                tangent = plane::unit(to - at);
        }
        at = to;
    };
    for (const PolyElement &e : s.poly)
        element(e.to.at, e.arc, e.direction);
    element(mouse, s.polyArcNext,
            s.poly.empty() ? s.polyDirection : std::nullopt);
}

// @impl 0f87-6b23-d30e-854b
void Viewer::drawOpeningPreview(QPainter &p)
{
    if (tools_.openingKind().empty() || now().gesture == Gesture::Pan)
        return;
    const json asked = tools_.openingAsked();
    const auto would =
        asked.is_null() ? std::nullopt : core_.openingAt(asked);
    if (!would)
        return;
    auto onScreen = [this](const QPolygonF &world) {
        QPolygonF q;
        for (QPointF w : world)
            q << port().toScreen(w);
        return q;
    };
    QPolygonF area;
    for (const json &c : would->at("area"))
        area << QPointF(c[0].get<double>(), c[1].get<double>());
    const QColor color =
        would->contains("problem") ? palette::over : palette::hover;
    QColor tint = color;
    tint.setAlpha(60);
    p.setPen(QPen(color, 1.5));
    p.setBrush(tint);
    p.drawPolygon(onScreen(area));
    p.setBrush(Qt::NoBrush);
    for (const QPolygonF &line :
         walls::symbol(tools_.openingKind(), area, asked["hinge"],
                       asked["swing"]))
        p.drawPolyline(onScreen(line));
}

void Viewer::drawSnap(QPainter &p)
{
    // A square on a point or vertex, a cross on a crossing, a ring on a
    // curve.
    const std::optional<ToolInput> &in = now().preview;
    if (now().tool == Tool::Select || tools_.picksFeatures() || !in ||
        in->kind == Candidate::Kind::Free)
        return;
    p.setPen(QPen(palette::hover, 1.5));
    p.setBrush(Qt::NoBrush);
    const QPointF c = port().toScreen(in->at);
    if (in->kind == Candidate::Kind::Intersection)
        graphics::drawCross(p, c, 6);
    else if (in->kind == Candidate::Kind::On)
        p.drawEllipse(c, 4, 4);
    else
        p.drawRect(QRectF(c.x() - 5, c.y() - 5, 10, 10));
}

void Viewer::drawPluginPreview(QPainter &p)
{
    // The point a plugin's tool would take, and where its note goes.
    const ToolState &t = now();
    if (t.tool != Tool::Plugin)
        return;
    p.setPen(QPen(palette::hover, 1.5));
    p.setBrush(Qt::NoBrush);
    if (t.pickPreview && t.pickPreview->kind == "point") {
        const QPointF c = port().toScreen(t.pickPreview->at);
        p.drawRect(QRectF(c.x() - 5, c.y() - 5, 10, 10));
    }
    for (const ToolPick &k : t.picked)
        if (k.kind == "point")
            p.drawEllipse(port().toScreen(k.at), 4, 4);
    drawPreviewNote(p);
}

void Viewer::drawBox(QPainter &p)
{
    if (now().gesture != Gesture::Box)
        return;
    QRectF box = QRectF(now().pressAt, now().mouse).normalized();
    bool window = now().mouse.x() >= now().pressAt.x();
    QColor c = palette::accent;
    p.save();
    p.setPen(QPen(c, 1, window ? Qt::SolidLine : Qt::DashLine));
    c.setAlpha(window ? 40 : 24);
    p.setBrush(c);
    p.drawRect(box);
    p.restore();
}

// @impl 0f87-6b19-dcd4-8dc3
void Viewer::drawPreviewNote(QPainter &p)
{
    // The note a last click would make, its leader at the mouse.
    const json *form = tools_.exactForm();
    bool text = tools_.plugin().value("text", false);
    if (!now().placing || (!form && !text))
        return;
    std::vector<Shape> points;
    points.reserve(now().picked.size());
    std::vector<const Shape *> in;
    json refs = json::array();
    for (const ToolPick &k : now().picked) {
        bool axis = k.value.is_object() && k.value.contains("frame");
        refs.push_back(axis ? k.value : json());
        if (axis) { // drawn from the refs, as a frame
            in.push_back(nullptr);
            continue;
        }
        const Shape *s = k.id.empty() ? nullptr : core_.shape(k.id);
        if (!s) {
            Shape pt;
            pt.kind = Shape::Kind::Point;
            pt.a = k.at;
            points.push_back(pt);
            s = &points.back();
        }
        in.push_back(s);
    }
    Shape note;
    note.type = QString::fromStdString(
        form ? form->value("type", "") : std::string("text"));
    json props = form ? form->value("props", json::object()) : json::object();
    note.role = text || !props.value("constraint", true) ? "annotation"
                                                         : "constraint";
    QPointF at = tools_.leaderAt(now().mouse);
    props[text ? "position" : "leader"] = {at.x(), at.y()};
    note.data = {{"props", props}, {"refs", refs}};
    p.save();
    p.setOpacity(0.8);
    drawNote(p, note, &in);
    p.restore();
}
