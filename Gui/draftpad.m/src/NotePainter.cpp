// How a constraint or an annotation is drawn, one kind after another.
#include "NotePainter.h"

#include "Graphics.h"
#include "Palette.h"
#include "Plane.h"

#include <QFontMetricsF>
#include <QPainter>

#include <algorithm>
#include <cmath>
#include <numbers>

using json = nlohmann::json;

using plane::dot;
using plane::foot;
using plane::numberText;
using plane::unit;

namespace {

constexpr double kDegrees = 180 / std::numbers::pi;

double cross(QPointF a, QPointF b) { return a.x() * b.y() - a.y() * b.x(); }

bool isRound(const Shape &s)
{
    return s.kind == Shape::Kind::Circle || s.kind == Shape::Kind::Arc;
}

} // namespace

NotePainter::NotePainter(QPainter &p, const Core &core, const ViewPort &port,
                         const EntityStyle &look, const QColor &behind)
    : p_(p), core_(core), port_(port), look_(look), behind_(behind),
      was_(p.font())
{
    // The text in the font and as high as its style says; its labels as
    // much further from what they are about.
    const QFont own = graphics::textFont(look, was_);
    away_ = std::max(1.0, QFontMetricsF(own).height() /
                              QFontMetricsF(was_).height());
    p_.setFont(own);
}

NotePainter::~NotePainter() { p_.setFont(was_); }

// @impl 0f87-6b19-b5f8-d7f9
void NotePainter::draw(const Shape &note, const Inputs *inputs)
{
    note_ = &note;
    preview_ = inputs != nullptr;
    const json &f = note.data;
    props_ = f.value("props", json::object());
    in_.clear();
    frames_.clear();
    const json refs = f.value("refs", json::array());
    for (const json &r : refs) {
        frames_.push_back(r.is_object() ? r.value("frame", "") : "");
        in_.push_back(r.is_string() ? core_.shape(r.get<std::string>())
                                    : nullptr);
    }
    if (inputs)
        in_ = *inputs;
    leader_.reset();
    if (const auto at = note.placeProp("leader"))
        leader_ = port_.toScreen(*at);
    value_ = f.value("measure", 0.0);
    const bool shown = note.role == "annotation" && f.contains("measure");
    if (!shown && props_.contains("value") && props_["value"].is_number())
        value_ = props_["value"].get<double>();

    p_.setPen(QPen(preview_ ? palette::hover : look_.color, look_.width,
                   graphics::penStyle(look_.line)));
    p_.setBrush(Qt::NoBrush);
    const QString &type = note.type;
    if (type == "coincident")
        coincident();
    else if (type == "horizontal" || type == "vertical")
        direction(type == "horizontal" ? "H" : "V");
    else if (type == "parallel")
        relation(QString::fromUtf8("∥"));
    else if (type == "orthogonal")
        relation(QString::fromUtf8("⊥"));
    else if (type == "collinear") // @impl 0f87-6b20-1a37-2adf
        relation(QString::fromUtf8("—"));
    else if (type == "tangent")
        relation("T");
    else if (type == "symmetric")
        symmetric();
    else if (type == "curveParameter")
        curveParameter();
    else if (type == "fixed")
        fixed();
    else if (type == "distance")
        distance();
    else if (type == "dx" || type == "dy")
        axisDistance(type == "dx");
    else if (type == "length")
        length();
    else if (type == "angle")
        angle();
    else if (type == "text")
        text();
}

// --- the inputs ------------------------------------------------------

const Shape *NotePainter::input(std::size_t i) const
{
    return i < in_.size() ? in_[i] : nullptr;
}

std::optional<QPointF> NotePainter::pointOf(std::size_t i) const
{
    if (const Shape *s = input(i); s && s->kind == Shape::Kind::Point)
        return port_.toScreen(s->a);
    if (i < frames_.size() && frames_[i] == "origin")
        return port_.toScreen({0, 0});
    return std::nullopt;
}

std::optional<NotePainter::Segment> NotePainter::lineOf(std::size_t i) const
{
    auto segment = [this](QPointF a, QPointF b) {
        return Segment(port_.toScreen(a), port_.toScreen(b));
    };
    if (const Shape *s = input(i)) {
        if (s->kind == Shape::Kind::Line)
            return segment(s->a, s->b);
        if (s->kind == Shape::Kind::Guide)
            return s->vertical
                       ? segment({s->position, 0}, {s->position, 1})
                       : segment({0, s->position}, {1, s->position});
    }
    if (i < frames_.size() && frames_[i] == "x-axis")
        return segment({0, 0}, {1, 0});
    if (i < frames_.size() && frames_[i] == "y-axis")
        return segment({0, 0}, {0, 1});
    return std::nullopt;
}

double NotePainter::gap(QPointF a, QPointF b) const
{
    return plane::distance(a, b) / port_.scale();
}

double NotePainter::valueOr(double measured) const
{
    return preview_ ? measured : value_;
}

std::optional<QPointF> NotePainter::crossing(const Segment &a,
                                             const Segment &b)
{
    const QPointF da = a.second - a.first, db = b.second - b.first;
    const double den = cross(da, db);
    if (std::abs(den) <= 1e-6 * plane::length(da) * plane::length(db))
        return std::nullopt;
    return a.first + da * (cross(b.first - a.first, db) / den);
}

// --- what notes are made of ------------------------------------------

void NotePainter::label(QPointF at, const QString &text)
{
    QRectF r = QFontMetricsF(p_.font()).boundingRect(text);
    r.moveCenter(at);
    p_.save();
    p_.setPen(Qt::NoPen);
    p_.setBrush(behind_);
    p_.drawRoundedRect(r.adjusted(-2, -1, 2, 1), 2, 2);
    p_.restore();
    p_.drawText(r, Qt::AlignCenter, text);
    hits_.push_back({r, note_->id});
}

void NotePainter::arrow(QPointF tip, QPointF from)
{
    const QPointF u = unit(tip - from), n(-u.y(), u.x());
    p_.save();
    p_.setBrush(p_.pen().color());
    p_.setPen(QPen(p_.pen().color(), p_.pen().widthF())); // solid
    p_.drawPolygon(
        QPolygonF({tip, tip - u * 8 + n * 3, tip - u * 8 - n * 3}));
    p_.restore();
}

void NotePainter::dimension(QPointF a, QPointF b, const QString &text)
{
    const QPointF d = b - a;
    if (plane::length(d) < 1) {
        label(a + QPointF(0, -14) * away_, text);
        return;
    }
    const QPointF n(-unit(d).y(), unit(d).x());
    const double off = leader_ ? dot(*leader_ - a, n) : -18;
    const double side = off >= 0 ? 1 : -1;
    const QPointF a2 = a + n * off, b2 = b + n * off;
    p_.drawLine(a, a2 + n * 4 * side);
    p_.drawLine(b, b2 + n * 4 * side);
    p_.drawLine(a2, b2);
    arrow(a2, b2);
    arrow(b2, a2);
    label((a2 + b2) / 2 + n * 9 * side * away_, text);
}

void NotePainter::beside(std::size_t i, const QString &letter)
{
    const Shape *s = input(i);
    if (const auto l = lineOf(i)) {
        const bool guide = s && s->kind == Shape::Kind::Guide;
        const QPointF mid = guide ? l->first : (l->first + l->second) / 2;
        const QPointF u = unit(l->second - l->first), n(-u.y(), u.x());
        label(mid + n * 12 * away_ + u * 10 * double(i), letter);
    } else if (s && isRound(*s)) {
        const double r = s->radius * port_.scale();
        label(port_.toScreen(s->a) + QPointF(0, -r - 10 * away_), letter);
    }
}

// --- constraints -----------------------------------------------------

void NotePainter::coincident()
{
    const std::optional<QPointF> at = pointOf(0) ? pointOf(0) : pointOf(1);
    if (!at)
        return;
    p_.save();
    p_.setBrush(p_.pen().color());
    p_.drawEllipse(*at, 3.5, 3.5);
    p_.restore();
    hits_.push_back({QRectF(*at - QPointF(4, 4), QSizeF(8, 8)), note_->id});
}

void NotePainter::direction(const QString &letter)
{
    if (lineOf(0))
        beside(0, letter);
    else if (const auto a = pointOf(0), b = pointOf(1); a && b)
        label((*a + *b) / 2 + QPointF(0, -12) * away_, letter);
}

void NotePainter::relation(const QString &letter)
{
    beside(0, letter);
    beside(1, letter);
}

void NotePainter::symmetric()
{
    const auto a = pointOf(0), b = pointOf(1);
    if (!a || !b)
        return;
    p_.setPen(QPen(p_.pen().color(), 1, Qt::DotLine));
    p_.drawLine(*a, *b);
    label((*a + *b) / 2, "S");
}

void NotePainter::curveParameter()
{
    if (const auto a = pointOf(0))
        label(*a + QPointF(10, -10), "t=" + numberText(value_));
}

void NotePainter::fixed()
{
    const Shape *s = input(0);
    std::optional<QPointF> at = pointOf(0);
    if (!at && s) // a line's start, a center
        at = port_.toScreen(s->a);
    if (!at)
        return;
    if (note_->role == "annotation" && s && s->kind == Shape::Kind::Point) {
        coordinates(*at, s->a);
        return;
    }
    // A ground symbol under it.
    const QPointF b = *at + QPointF(0, 4);
    const QPolygonF ground({b, b + QPointF(-6, 9), b + QPointF(6, 9)});
    p_.drawPolygon(ground);
    for (int k = -6; k <= 6; k += 4)
        p_.drawLine(b + QPointF(k, 9), b + QPointF(k - 3, 13));
    hits_.push_back({ground.boundingRect(), note_->id});
}

// --- dimensions ------------------------------------------------------

void NotePainter::coordinates(QPointF at, QPointF world)
{
    const QPointF to = leader_.value_or(at + QPointF(30, -24));
    p_.drawLine(at, to);
    label(to, "(" + numberText(world.x()) + ", " + numberText(world.y()) +
                  ")");
}

void NotePainter::distance()
{
    std::optional<QPointF> a = pointOf(0), b = pointOf(1);
    const auto l0 = lineOf(0), l1 = lineOf(1);
    if (!a && !b && l0 && l1) {
        // @impl 0f87-6b21-165f-64bc
        // Lines that cross: zero, where they do (extended).
        if (const auto o = crossing(*l0, *l1)) {
            if (leader_)
                p_.drawLine(*o, *leader_);
            label(leader_.value_or(*o + QPointF(0, -14)),
                  numberText(valueOr(0)));
            return;
        }
        a = l0->first;
    }
    if (a && !b && l1)
        b = foot(*a, l1->first, l1->second);
    else if (!a && b && l0)
        a = foot(*b, l0->first, l0->second);
    if (a && b)
        dimension(*a, *b, numberText(valueOr(gap(*a, *b))));
}

void NotePainter::axisDistance(bool horizontal)
{
    const std::optional<QPointF> a = pointOf(0), b = pointOf(1);
    if (!a || !b)
        return;
    QPointF a2, b2, off;
    double apart = 0;
    if (horizontal) {
        const double y =
            leader_ ? leader_->y() : std::min(a->y(), b->y()) - 18;
        a2 = {a->x(), y};
        b2 = {b->x(), y};
        off = {0, -9};
        apart = std::abs(b->x() - a->x());
    } else {
        const double x =
            leader_ ? leader_->x() : std::max(a->x(), b->x()) + 18;
        a2 = {x, a->y()};
        b2 = {x, b->y()};
        off = {14, 0};
        apart = std::abs(b->y() - a->y());
    }
    p_.drawLine(*a, a2);
    p_.drawLine(*b, b2);
    p_.drawLine(a2, b2);
    arrow(a2, b2);
    arrow(b2, a2);
    label((a2 + b2) / 2 + off * away_,
          numberText(valueOr(apart / port_.scale())));
}

void NotePainter::length()
{
    const Shape *s = input(0);
    if (const auto l = lineOf(0))
        dimension(l->first, l->second,
                  numberText(valueOr(gap(l->first, l->second))));
    else if (s && isRound(*s))
        radius(*s);
}

void NotePainter::radius(const Shape &circle)
{
    const QPointF c = port_.toScreen(circle.a);
    const double r = circle.radius * port_.scale();
    const QPointF u = leader_ ? unit(*leader_ - c) : QPointF(0.7071, -0.7071);
    const QPointF on = c + u * r;
    const bool diameter = note_->prop("measure") == "diameter";
    p_.drawLine(diameter ? c - u * r : c, on);
    arrow(on, c);
    if (diameter)
        arrow(c - u * r, c);
    const QPointF at = leader_.value_or(c + u * (r + 16));
    if (leader_ && plane::distance(at, c) > r)
        p_.drawLine(on, at);
    label(at, (diameter ? QString::fromUtf8("⌀") : "R") +
                  numberText(valueOr(circle.radius * (diameter ? 2 : 1))));
}

void NotePainter::angle()
{
    const auto l0 = lineOf(0), l1 = lineOf(1);
    const auto o = l0 && l1 ? crossing(*l0, *l1) : std::nullopt;
    if (!o)
        return;
    const QPointF da = l0->second - l0->first, db = l1->second - l1->first;
    const double r = leader_ ? plane::distance(*leader_, *o) : 40;
    // Screen y points down: the drawing's angles turn the other way.
    const double from = std::atan2(-da.y(), da.x()) * kDegrees;
    const double to = std::atan2(-db.y(), db.x()) * kDegrees;
    const double sweep = valueOr(std::fmod(to - from + 360, 180.0));
    graphics::drawArc(p_, *o, r, from, sweep);
    const double mid = (from + sweep / 2) / kDegrees;
    label(*o + QPointF(std::cos(mid), -std::sin(mid)) * (r + 12 * away_),
          numberText(sweep) + QString::fromUtf8("°"));
}

void NotePainter::text()
{
    const auto placed = note_->placeProp("position");
    if (!placed && preview_)
        return;
    const QPointF at = port_.toScreen(placed.value_or(QPointF(0, 0)));
    if (const Shape *s = input(0)) {
        QPointF to = port_.toScreen(s->a);
        if (s->kind == Shape::Kind::Line)
            to = (to + port_.toScreen(s->b)) / 2;
        p_.drawLine(at, to);
        arrow(to, at);
    }
    label(at, preview_ ? QObject::tr("Text")
                       : QString::fromStdString(note_->prop("text")));
}
