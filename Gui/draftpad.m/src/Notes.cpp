// The viewer's plugin tools (constraints and annotations made from
// clicks, as tools.list describes them) and how it draws them.
#include "Viewer.h"

#include "Palette.h"
#include "Plane.h"
#include "Settings.h"

#include <QContextMenuEvent>
#include <QFontMetricsF>
#include <QInputDialog>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>

using json = nlohmann::json;

using plane::dot;
using plane::foot;
using plane::numberText;
using plane::unit;

namespace {

void arrow(QPainter &p, QPointF tip, QPointF from)
{
    QPointF u = unit(tip - from), n(-u.y(), u.x());
    QPolygonF head({tip, tip - u * 8 + n * 3, tip - u * 8 - n * 3});
    p.save();
    p.setBrush(p.pen().color());
    p.setPen(QPen(p.pen().color(), p.pen().widthF())); // solid
    p.drawPolygon(head);
    p.restore();
}

} // namespace

// --- tools ----------------------------------------------------------------

void Viewer::setPluginTool(const json &tool, bool persistent)
{
    plugin_ = tool;
    setTool(Tool::Plugin, persistent);
}

QString Viewer::toolKey() const
{
    switch (tool_) {
    case Tool::Point:
        return "point";
    case Tool::Line:
        return "line";
    case Tool::Circle:
        return "circle";
    case Tool::Arc:
        return "arc";
    case Tool::Polyline:
        return "polyline";
    case Tool::Split:
        return "split";
    case Tool::Cut:
        return "cut";
    case Tool::Relimit:
        return "relimit";
    case Tool::Symmetry:
        return "symmetry";
    case Tool::Wall:
        return "wall";
    case Tool::Opening:
    case Tool::Door:
    case Tool::Window:
        return QString::fromStdString(openingKind());
    case Tool::Plugin:
        return "tool:" + QString::fromStdString(plugin_.value("name", ""));
    case Tool::Select:
        return "select";
    }
    return QString();
}

const json &Viewer::forms() const
{
    // A reference into the tool, never into a copy: exactForm() returns
    // a pointer to one of these.
    static const json none = json::array();
    auto it = plugin_.find("forms");
    return it != plugin_.end() && it->is_array() ? *it : none;
}

std::vector<std::string> Viewer::nextKinds() const
{
    // The kinds the forms still taking more inputs want next.
    std::vector<std::string> next;
    for (const json &form : forms()) {
        const json &in = form["inputs"];
        if (in.size() <= picked_.size())
            continue;
        bool prefix = true;
        for (std::size_t i = 0; i < picked_.size(); ++i)
            prefix = prefix && in[i] == picked_[i].kind;
        std::string k = in[picked_.size()];
        if (prefix && std::find(next.begin(), next.end(), k) == next.end())
            next.push_back(k);
    }
    return next;
}

const json *Viewer::exactForm() const
{
    for (const json &form : forms()) {
        const json &in = form["inputs"];
        if (in.size() != picked_.size())
            continue;
        bool same = true;
        for (std::size_t i = 0; i < picked_.size(); ++i)
            same = same && in[i] == picked_[i].kind;
        if (same)
            return &form;
    }
    return nullptr;
}

// @impl 0f87-6b19-b5f8-84b4
std::optional<Viewer::Picked> Viewer::pick(QPointF screen)
{
    look(screen);
    std::vector<std::string> next = nextKinds();
    auto wants = [&](const std::string &k) {
        return std::find(next.begin(), next.end(), k) != next.end();
    };
    // A point where there is one, a vertex or a crossing comes first;
    // but a vertex gives way to its own feature when the tool takes it
    // (a click on the middle of a line is a click on the line).
    const Candidate &c = under_.candidates.front();
    bool yields = false;
    if (c.kind == Candidate::Kind::Vertex && c.input.is_object())
        if (const Shape *f = core_.shape(c.input.value("feature", "")))
            for (const std::string &k : f->inputKinds())
                yields = yields || (k != "point" && k != "feature" &&
                                    wants(k));
    if (wants("point") && c.dof == 0 && !yields) {
        std::string id = c.kind == Candidate::Kind::Point && c.input.is_string()
                             ? c.input.get<std::string>()
                             : std::string();
        return Picked{"point", c.input, c.at, id};
    }
    // @impl 0f87-6b19-e19a-543b
    // The frame, on the overlay or the origin reference: the origin
    // for a point, an axis for a line.
    if (std::string id = frameAt(screen); !id.empty()) {
        const Shape *f = core_.shape(id);
        for (const std::string &k : f->inputKinds())
            if (wants(k))
                return Picked{k, Core::refOf(id), f->a, id};
        return std::nullopt;
    }
    // Then the nearest feature of a kind the tool takes.
    for (const std::string &id : under_.features) {
        const Shape *s = core_.shape(id);
        if (!s)
            continue;
        bool taken = false;
        for (const Picked &k : picked_)
            taken = taken || k.id == id;
        if (taken)
            continue;
        for (const std::string &k : s->inputKinds())
            if (wants(k))
                return Picked{k, id, toWorld(screen), id};
    }
    return std::nullopt;
}

void Viewer::clickPlugin(QPointF screen)
{
    QPointF w = toWorld(screen);
    bool text = plugin_.value("text", false);
    if (placing_) {
        makePlugin(leaderAt(screen));
        return;
    }
    if (text && picked_.empty()) {
        // A text: on a feature, a leader to it; elsewhere, free.
        if (auto k = pick(screen)) {
            picked_.push_back(*k);
            placing_ = true;
            updatePrompt();
            update();
        } else {
            makePlugin(w);
        }
        return;
    }
    std::optional<Picked> k = pick(screen);
    if (!k) {
        emit prompt(tr("Nothing here that %1 takes")
                        .arg(QString::fromStdString(
                            plugin_.value("label", ""))));
        return;
    }
    picked_.push_back(*k);
    if (exactForm()) {
        if (plugin_.value("leader", false)) {
            placing_ = true;
            updatePrompt();
            update();
        } else {
            makePlugin(std::nullopt);
        }
        return;
    }
    if (nextKinds().empty()) { // no form goes on from here
        picked_.pop_back();
        emit prompt(tr("Nothing here that %1 takes")
                        .arg(QString::fromStdString(
                            plugin_.value("label", ""))));
        return;
    }
    updatePrompt();
    update();
}

void Viewer::makePlugin(std::optional<QPointF> at)
{
    const json *form = exactForm();
    if (!form) {
        finish();
        return;
    }
    json props = form->value("props", json::object());
    if (plugin_.value("text", false)) {
        std::optional<QString> t =
            askText ? askText()
                    : std::optional<QString>(QInputDialog::getText(
                          this, tr("Text"), tr("Text:")));
        if (!t || t->isEmpty()) {
            finish();
            return;
        }
        props["text"] = t->toStdString();
        if (at)
            props["position"] = {at->x(), at->y()};
    } else if (at) {
        props["leader"] = {at->x(), at->y()};
    }
    json refs = json::array();
    for (const Picked &k : picked_)
        refs.push_back(k.value);
    core_.run("feature.create", {{"type", (*form)["type"]},
                                 {"refs", refs},
                                 {"props", props}});
    finish();
}

QPointF Viewer::leaderAt(QPointF screen)
{
    QPointF w = toWorld(screen);
    if (!shift_)
        return w;
    // @impl 0f87-6b19-dcd4-8dc3
    // With shift, the leader snaps as an input does.
    if (auto r = core_.run("input.snap", {{"at", {w.x(), w.y()}}}))
        w = {(*r)["at"][0].get<double>(), (*r)["at"][1].get<double>()};
    return w;
}

// @impl 0f87-6b19-dcd4-8dc3
void Viewer::drawPreviewNote(QPainter &p)
{
    // The note a last click would make, its leader at the mouse.
    const json *form = exactForm();
    bool text = plugin_.value("text", false);
    if (!placing_ || (!form && !text))
        return;
    std::vector<Shape> points;
    points.reserve(picked_.size());
    std::vector<const Shape *> in;
    json refs = json::array();
    for (const Picked &k : picked_) {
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
    QPointF at = leaderAt(mouse_);
    props[text ? "position" : "leader"] = {at.x(), at.y()};
    note.data = {{"props", props}, {"refs", refs}};
    std::size_t hits = noteHits_.size();
    p.save();
    p.setOpacity(0.8);
    drawNote(p, note, &in);
    p.restore();
    noteHits_.resize(hits); // a preview is not picked
}

std::string Viewer::featureAt(QPointF screen)
{
    // Notes first: they are drawn over the geometry; then the frame.
    for (auto it = noteHits_.rbegin(); it != noteHits_.rend(); ++it)
        if (it->first.adjusted(-3, -3, 3, 3).contains(screen))
            return it->second;
    if (std::string id = frameAt(screen); !id.empty())
        return id;
    // @impl 0f87-6b19-fa5e-d130
    // On the canvas, what is selected is on the active tab; another
    // tab's geometry is there for the tools, and in the tree.
    look(screen);
    const bool whole =
        !picker && (tool_ == Tool::Select || tool_ == Tool::Symmetry);
    for (const std::string &id : under_.features)
        if (const Shape *s = core_.shape(id); s && core_.onActiveTab(*s)) {
            // @impl 0f87-6b22-88ef-7110
            // A face is for the tools that take a line; what is selected
            // or copied is its wall.
            if (s->face && whole)
                return s->owner;
            // @impl 0f87-6b23-d30e-854b
            // In an opening, the opening, not its wall's line.
            if (s->axis && whole)
                for (const std::string &other : under_.features)
                    if (const Shape *o = core_.shape(other);
                        o && o->isOpening() && core_.onActiveTab(*o))
                        return other;
            return id;
        }
    // A door by its leaf or its arc, which are out of the wall.
    if (whole)
        for (const Shape &s : core_.shapes()) {
            if (!s.isOpening() || !s.active || !core_.onActiveTab(s) ||
                !core_.shown(s))
                continue;
            for (const QPolygonF &line : walls::symbol(s))
                for (qsizetype i = 1; i < line.size(); ++i) {
                    const QPointF a = toScreen(line[i - 1]);
                    const QPointF d = toScreen(line[i]) - a, m = screen - a;
                    const double len = QPointF::dotProduct(d, d);
                    const double t =
                        len > 0 ? std::clamp(
                                      QPointF::dotProduct(m, d) / len, 0.0,
                                      1.0)
                                : 0;
                    const QPointF off = m - d * t;
                    if (std::hypot(off.x(), off.y()) <= kPick)
                        return s.id;
                }
        }
    return std::string();
}

void Viewer::contextMenuEvent(QContextMenuEvent *e)
{
    // @impl 0f87-6b1f-f7f9-6342
    // A right click ends a polyline at the last point made; nothing is
    // added where it is.
    if (tool_ == Tool::Polyline && !inputs_.empty()) {
        complete();
        return;
    }
    std::string id = featureAt(e->pos());
    if (!id.empty())
        emit contextMenuAsked(id, e->globalPos());
}

// --- drawing --------------------------------------------------------------

// @impl 0f87-6b22-5a9a-6a83
EntityStyle Viewer::noteLook(const Shape &s) const
{
    const bool annotation = s.role == "annotation";
    EntityStyle look =
        defaultStyle(annotation ? Entity::Annotation : Entity::Constraint);
    if (page_)
        return look;
    if (core_.selected(s.id) || s.id == hoverId_) {
        look.color = core_.selected(s.id) ? palette::selected
                                          : palette::hover;
        look.width = std::max(2.0, look.width + 0.8);
    } else if (!annotation) {
        // @impl 0f87-6b19-b5f8-d7f9
        if (core_.overConstrained(s.id))
            look.color = defaultStyle(Entity::ConstraintOver).color;
        // @impl 0f87-6b19-e83a-7df9
        // Orange once the constraints linked with it leave no degree of
        // freedom.
        else if (core_.groupFull(s.id))
            look.color = defaultStyle(Entity::ConstraintFull).color;
    }
    return look;
}

// @impl 0f87-6b19-b5f8-d7f9
void Viewer::drawNote(QPainter &p, const Shape &s,
                      const std::vector<const Shape *> *inputs)
{
    // The text in the font and as high as its style says; its labels as
    // much further from what they are about.
    struct Font {
        QPainter &p;
        QFont was;
        ~Font() { p.setFont(was); }
    } const font{p, p.font()};
    const json &f = s.data;
    const json props = f.value("props", json::object());
    const bool preview = inputs != nullptr;
    std::vector<const Shape *> in;
    if (inputs)
        in = *inputs;
    else
        for (const json &r : f.value("refs", json::array()))
            in.push_back(r.is_string() ? core_.shape(r.get<std::string>())
                                       : nullptr);
    // A frame reference: the x or y axis, through the origin.
    std::vector<json> frames;
    for (const json &r : f.value("refs", json::array()))
        frames.push_back(r.is_object() ? r.value("frame", "") : "");
    const EntityStyle look = noteLook(s);
    p.setPen(QPen(preview ? palette::hover : look.color, look.width,
                  graphics::penStyle(look.line)));
    p.setBrush(Qt::NoBrush);
    const QFont own = graphics::textFont(look, font.was);
    const double away = std::max(1.0, QFontMetricsF(own).height() /
                                          QFontMetricsF(font.was).height());
    p.setFont(own);
    QFontMetricsF fm(p.font());
    QColor behind = page_ ? QColor(Qt::white)
                          : ViewSettings::current().background;
    behind.setAlpha(200);
    std::optional<QPointF> leader;
    if (props.contains("leader") && props["leader"].is_array())
        leader = toScreen({props["leader"][0].get<double>(),
                           props["leader"][1].get<double>()});

    auto label = [&](QPointF at, const QString &text) {
        QRectF r = fm.boundingRect(text);
        r.moveCenter(at);
        p.save();
        p.setPen(Qt::NoPen);
        p.setBrush(behind);
        p.drawRoundedRect(r.adjusted(-2, -1, 2, 1), 2, 2);
        p.restore();
        p.drawText(r, Qt::AlignCenter, text);
        noteHits_.push_back({r, s.id});
    };
    auto pointOf = [&](std::size_t i) -> std::optional<QPointF> {
        if (i < in.size() && in[i] && in[i]->kind == Shape::Kind::Point)
            return toScreen(in[i]->a);
        if (i < frames.size() && frames[i] == "origin")
            return toScreen({0, 0});
        return std::nullopt;
    };
    // A line as two screen points: segments, guides and axes.
    auto lineOf = [&](std::size_t i)
        -> std::optional<std::pair<QPointF, QPointF>> {
        if (i < in.size() && in[i]) {
            const Shape &g = *in[i];
            if (g.kind == Shape::Kind::Line)
                return std::pair{toScreen(g.a), toScreen(g.b)};
            if (g.kind == Shape::Kind::Guide)
                return g.vertical
                           ? std::pair{toScreen({g.position, 0}),
                                       toScreen({g.position, 1})}
                           : std::pair{toScreen({0, g.position}),
                                       toScreen({1, g.position})};
        }
        if (i < frames.size() && frames[i] == "x-axis")
            return std::pair{toScreen({0, 0}), toScreen({1, 0})};
        if (i < frames.size() && frames[i] == "y-axis")
            return std::pair{toScreen({0, 0}), toScreen({0, 1})};
        return std::nullopt;
    };
    double value = props.contains("value") && props["value"].is_number()
                       ? props["value"].get<double>()
                       : f.value("measure", 0.0);
    if (s.role == "annotation" && f.contains("measure"))
        value = f["measure"].get<double>();
    // A preview has no value yet: what it measures, on the screen.
    auto measured = [&](double v) { return preview ? v : value; };
    auto gap = [&](QPointF a, QPointF b) {
        return plane::distance(a, b) / view_.scale;
    };

    // A dimension between two screen points, its line through the
    // leader (or a little off when there is none).
    auto dimension = [&](QPointF a, QPointF b, const QString &text) {
        QPointF d = b - a;
        if (plane::length(d) < 1) {
            label(a + QPointF(0, -14) * away, text);
            return;
        }
        QPointF n(-unit(d).y(), unit(d).x());
        double off = leader ? dot(*leader - a, n) : -18;
        QPointF a2 = a + n * off, b2 = b + n * off;
        QPointF ext = n * (off >= 0 ? 4 : -4);
        p.drawLine(a, a2 + ext);
        p.drawLine(b, b2 + ext);
        p.drawLine(a2, b2);
        arrow(p, a2, b2);
        arrow(p, b2, a2);
        label((a2 + b2) / 2 + n * (off >= 0 ? 9 : -9) * away, text);
    };
    // A small pictogram beside a line, or between two points.
    auto picto = [&](std::size_t i, const QString &text) {
        if (auto l = lineOf(i)) {
            QPointF mid = (l->first + l->second) / 2;
            if (in[i] && in[i]->kind == Shape::Kind::Guide)
                mid = toScreen({0, 0}) + (l->first - toScreen({0, 0}));
            QPointF u = unit(l->second - l->first), n(-u.y(), u.x());
            label(mid + n * 12 * away + u * 10 * double(i), text);
        } else if (i < in.size() && in[i] &&
                   (in[i]->kind == Shape::Kind::Circle ||
                    in[i]->kind == Shape::Kind::Arc)) {
            QPointF c = toScreen(in[i]->a);
            label(c + QPointF(0, -in[i]->radius * view_.scale - 10 * away),
                  text);
        }
    };

    const QString type = s.type;
    if (type == "coincident") {
        std::optional<QPointF> at = pointOf(0) ? pointOf(0) : pointOf(1);
        if (at) {
            p.save();
            p.setBrush(p.pen().color());
            p.drawEllipse(*at, 3.5, 3.5);
            p.restore();
            noteHits_.push_back({QRectF(*at - QPointF(4, 4), QSizeF(8, 8)),
                                 s.id});
        }
    } else if (type == "horizontal" || type == "vertical") {
        QString t = type == "horizontal" ? "H" : "V";
        if (lineOf(0))
            picto(0, t);
        else if (auto a = pointOf(0), b = pointOf(1); a && b)
            label((*a + *b) / 2 + QPointF(0, -12) * away, t);
    } else if (type == "parallel" || type == "orthogonal" ||
               type == "tangent" || type == "collinear") {
        // @impl 0f87-6b20-1a37-2adf
        QString t = type == "parallel"     ? QString::fromUtf8("∥")
                    : type == "orthogonal" ? QString::fromUtf8("⊥")
                    : type == "collinear"  ? QString::fromUtf8("—")
                                           : "T";
        picto(0, t);
        picto(1, t);
    } else if (type == "symmetric") {
        if (auto a = pointOf(0), b = pointOf(1); a && b) {
            p.setPen(QPen(p.pen().color(), 1, Qt::DotLine));
            p.drawLine(*a, *b);
            label((*a + *b) / 2, "S");
        }
    } else if (type == "curveParameter") {
        if (auto a = pointOf(0))
            label(*a + QPointF(10, -10), "t=" + numberText(value));
    } else if (type == "fixed") {
        std::optional<QPointF> at = pointOf(0);
        if (!at && !in.empty() && in[0]) // a line's start, a center
            at = toScreen(in[0]->a);
        if (!at)
            return;
        if (s.role == "annotation" && in[0] &&
            in[0]->kind == Shape::Kind::Point) {
            // The x-y annotation: the coordinates, on a leader.
            QPointF to = leader ? *leader : *at + QPointF(30, -24);
            p.drawLine(*at, to);
            label(to, "(" + numberText(in[0]->a.x()) + ", " +
                          numberText(in[0]->a.y()) + ")");
        } else {
            // Fixed: a ground symbol under it.
            QPointF b = *at + QPointF(0, 4);
            QPolygonF tri({b, b + QPointF(-6, 9), b + QPointF(6, 9)});
            p.drawPolygon(tri);
            for (int k = -6; k <= 6; k += 4)
                p.drawLine(b + QPointF(k, 9), b + QPointF(k - 3, 13));
            noteHits_.push_back({tri.boundingRect(), s.id});
        }
    } else if (type == "distance") {
        std::optional<QPointF> a = pointOf(0), b = pointOf(1);
        auto l0 = lineOf(0), l1 = lineOf(1);
        if (a && !b && l1)
            b = foot(*a, l1->first, l1->second);
        else if (!a && b && l0)
            a = foot(*b, l0->first, l0->second);
        else if (!a && !b && l0 && l1) {
            // @impl 0f87-6b21-165f-64bc
            // Lines that cross: zero, where they do (extended).
            QPointF da = l0->second - l0->first, db = l1->second - l1->first;
            double den = da.x() * db.y() - da.y() * db.x();
            if (std::abs(den) >
                1e-6 * plane::length(da) * plane::length(db)) {
                QPointF w = l1->first - l0->first;
                QPointF o = l0->first +
                            da * ((w.x() * db.y() - w.y() * db.x()) / den);
                QPointF at = leader ? *leader : o + QPointF(0, -14);
                if (leader)
                    p.drawLine(o, at);
                label(at, numberText(measured(0)));
                return;
            }
            a = l0->first;
            b = foot(*a, l1->first, l1->second);
        }
        if (a && b)
            dimension(*a, *b, numberText(measured(gap(*a, *b))));
    } else if (type == "dx" || type == "dy") {
        std::optional<QPointF> a = pointOf(0), b = pointOf(1);
        if (!a || !b)
            return;
        QPointF a2, b2;
        if (type == "dx") {
            double y = leader ? leader->y() : std::min(a->y(), b->y()) - 18;
            a2 = {a->x(), y};
            b2 = {b->x(), y};
        } else {
            double x = leader ? leader->x() : std::max(a->x(), b->x()) + 18;
            a2 = {x, a->y()};
            b2 = {x, b->y()};
        }
        p.drawLine(*a, a2);
        p.drawLine(*b, b2);
        p.drawLine(a2, b2);
        arrow(p, a2, b2);
        arrow(p, b2, a2);
        QPointF n = (type == "dx" ? QPointF(0, -9) : QPointF(14, 0)) * away;
        label((a2 + b2) / 2 + n,
              numberText(measured(type == "dx"
                                  ? std::abs(b->x() - a->x()) / view_.scale
                                  : std::abs(b->y() - a->y()) /
                                        view_.scale)));
    } else if (type == "length") {
        if (auto l = lineOf(0)) {
            dimension(l->first, l->second,
                      numberText(measured(gap(l->first, l->second))));
        } else if (!in.empty() && in[0] &&
                   (in[0]->kind == Shape::Kind::Circle ||
                    in[0]->kind == Shape::Kind::Arc)) {
            QPointF c = toScreen(in[0]->a);
            double r = in[0]->radius * view_.scale;
            QPointF u = leader ? unit(*leader - c) : QPointF(0.7071, -0.7071);
            bool diameter = props.value("measure", "") == "diameter";
            QPointF from = diameter ? c - u * r : c;
            p.drawLine(from, c + u * r);
            arrow(p, c + u * r, c);
            if (diameter)
                arrow(p, c - u * r, c);
            QPointF at = leader ? *leader : c + u * (r + 16);
            if (leader && plane::distance(at, c) > r)
                p.drawLine(c + u * r, at);
            label(at, (diameter ? QString::fromUtf8("⌀") : "R") +
                          numberText(measured(in[0]->radius *
                                          (diameter ? 2 : 1))));
        }
    } else if (type == "angle") {
        auto l0 = lineOf(0), l1 = lineOf(1);
        if (!l0 || !l1)
            return;
        // Where the lines cross, in screen coordinates.
        QPointF da = l0->second - l0->first, db = l1->second - l1->first;
        double den = da.x() * db.y() - da.y() * db.x();
        if (std::abs(den) < 1e-9)
            return;
        QPointF w = l1->first - l0->first;
        QPointF o = l0->first + da * ((w.x() * db.y() - w.y() * db.x()) / den);
        double r = leader ? plane::distance(*leader, o) : 40;
        // Screen y points down: the drawing's angles turn the other way.
        double a0 = std::atan2(-da.y(), da.x()) * 180 / std::numbers::pi;
        if (preview) {
            double a1 = std::atan2(-db.y(), db.x()) * 180 / std::numbers::pi;
            value = std::fmod(a1 - a0 + 360, 180.0);
        }
        QRectF box(o.x() - r, o.y() - r, 2 * r, 2 * r);
        QPainterPath path;
        path.arcMoveTo(box, a0);
        path.arcTo(box, a0, value);
        p.drawPath(path);
        double mid = (a0 + value / 2) * std::numbers::pi / 180;
        label(o + QPointF(std::cos(mid), -std::sin(mid)) * (r + 12 * away),
              numberText(value) + QString::fromUtf8("°"));
    } else if (type == "text") {
        if (!props.contains("position"))
            return;
        QPointF at = toScreen({props["position"][0].get<double>(),
                               props["position"][1].get<double>()});
        if (!in.empty() && in[0]) {
            QPointF to = toScreen(in[0]->a);
            if (in[0]->kind == Shape::Kind::Line)
                to = (toScreen(in[0]->a) + toScreen(in[0]->b)) / 2;
            p.drawLine(at, to);
            arrow(p, to, at);
        }
        label(at, preview ? tr("Text")
                          : QString::fromStdString(props.value("text", "")));
    }
}
