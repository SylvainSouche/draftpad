// What the viewer draws over the drawing, fixed on the screen: the
// rulers along its top and left edges, from which guides are dragged,
// and the x-y axis overlay in its lower-left corner.
#include "Viewer.h"

#include "Palette.h"
#include "Settings.h"
#include "Plane.h"

#include <QFontMetricsF>
#include <QPainter>

#include <algorithm>
#include <cmath>

using plane::distanceToSegment;

namespace {

/// The overlay's origin and arm length, in pixels from the lower-left
/// corner.
constexpr double kAxisInset = 34, kAxisArm = 38;

/// Tick spacing in drawing units: 1, 2 or 5 times a power of ten, at
/// least 60 pixels apart.
double tickStep(double scale)
{
    double raw = 60 / scale;
    double p = std::pow(10, std::floor(std::log10(raw)));
    for (double m : {1, 2, 5, 10})
        if (m * p >= raw)
            return m * p;
    return 10 * p;
}

} // namespace

bool Viewer::inRuler(QPointF s) const
{
    return s.x() < kRuler || s.y() < kRuler;
}

// @impl 0f87-6b19-e19a-87dc
void Viewer::drawRulers(QPainter &p)
{
    p.save();
    p.setRenderHint(QPainter::Antialiasing, false);
    QFont f = p.font();
    f.setPixelSize(9);
    p.setFont(f);
    const double w = width(), h = height();
    p.fillRect(QRectF(0, 0, w, kRuler), palette::rulerBack);
    p.fillRect(QRectF(0, 0, kRuler, h), palette::rulerBack);
    p.setPen(palette::rulerInk);
    p.drawLine(QPointF(kRuler, kRuler - 0.5), QPointF(w, kRuler - 0.5));
    p.drawLine(QPointF(kRuler - 0.5, kRuler), QPointF(kRuler - 0.5, h));
    double step = tickStep(view_.scale), minor = step / 5;
    // The top ruler: x.
    QPointF left = toWorld({kRuler, 0}), right = toWorld({w, 0});
    for (double x = std::floor(left.x() / minor) * minor; x <= right.x();
         x += minor) {
        double sx = toScreen({x, 0}).x();
        if (sx < kRuler)
            continue;
        bool major = std::abs(std::remainder(x, step)) < minor / 2;
        p.drawLine(QPointF(sx, kRuler - (major ? 9 : 4)),
                   QPointF(sx, kRuler));
        if (major)
            p.drawText(QPointF(sx + 2, 9),
                       plane::numberText(std::round(x / step) * step, 6));
    }
    // The left ruler: y, upwards.
    QPointF top = toWorld({0, kRuler}), bottom = toWorld({0, h});
    for (double y = std::floor(bottom.y() / minor) * minor; y <= top.y();
         y += minor) {
        double sy = toScreen({0, y}).y();
        if (sy < kRuler)
            continue;
        bool major = std::abs(std::remainder(y, step)) < minor / 2;
        p.drawLine(QPointF(kRuler - (major ? 9 : 4), sy),
                   QPointF(kRuler, sy));
        if (major) {
            p.save();
            p.translate(9, sy - 2);
            p.rotate(-90);
            p.drawText(QPointF(0, 0),
                       plane::numberText(std::round(y / step) * step, 6));
            p.restore();
        }
    }
    // Where the mouse is, on both.
    if (!inRuler(mouse_) || gesture_ == Gesture::Ruler) {
        p.setPen(palette::hover);
        p.drawLine(QPointF(mouse_.x(), 0), QPointF(mouse_.x(), kRuler));
        p.drawLine(QPointF(0, mouse_.y()), QPointF(kRuler, mouse_.y()));
    }
    p.fillRect(QRectF(0, 0, kRuler, kRuler), palette::rulerBack);
    p.restore();
}

// @impl 0f87-6b19-e19a-87dc
void Viewer::drawGuidePreview(QPainter &p)
{
    // The guide a drag from a ruler would drop, dashed, once the mouse
    // has left the ruler.
    if (gesture_ != Gesture::Ruler || inRuler(mouse_))
        return;
    QPointF at = toScreen(leaderAt(mouse_));
    p.save();
    const EntityStyle look = defaultStyle(Entity::Guide);
    p.setPen(QPen(look.color, look.width + 0.5,
                  graphics::penStyle(look.line)));
    if (guideVertical_)
        p.drawLine(QPointF(at.x(), 0), QPointF(at.x(), height()));
    else
        p.drawLine(QPointF(0, at.y()), QPointF(width(), at.y()));
    p.restore();
}

// @impl 0f87-6b1a-7566-cd71
// The guide being dropped or dragged: whether vertical, and its place.
std::optional<std::pair<bool, double>> Viewer::movingGuide()
{
    if (gesture_ == Gesture::Ruler && !inRuler(mouse_)) {
        QPointF w = leaderAt(mouse_);
        return std::pair(guideVertical_, guideVertical_ ? w.x() : w.y());
    }
    if (const Shape *g = core_.shape(guideId_);
        g && gesture_ == Gesture::Drag)
        return std::pair(g->vertical, g->position);
    return std::nullopt;
}

QString Viewer::guideValueText()
{
    auto g = movingGuide();
    if (!g)
        return QString();
    // As many decimals as a pixel is worth, as in the status bar.
    int d = std::clamp(int(std::ceil(-std::log10(1 / view_.scale))), 0, 6);
    return QString("%1 = %2 %3")
        .arg(g->first ? "x" : "y")
        .arg(g->second, 0, 'f', d)
        .arg(core_.unit());
}

void Viewer::drawGuideValue(QPainter &p)
{
    auto g = movingGuide();
    if (!g)
        return;
    const bool vertical = g->first;
    const double value = g->second;
    QString text = guideValueText();
    // Beside the line, at the mouse: right of a vertical guide, above a
    // horizontal one.
    QPointF line = toScreen(vertical ? QPointF(value, 0) : QPointF(0, value));
    QPointF at = vertical ? QPointF(line.x() + 8, mouse_.y() - 8)
                          : QPointF(mouse_.x() + 8, line.y() - 8);
    QFontMetricsF m(p.font());
    QRectF box = m.boundingRect(text).adjusted(-5, -3, 5, 3);
    box.moveBottomLeft(at);
    p.save();
    p.setPen(QPen(palette::guide, 1));
    p.setBrush(QColor(255, 255, 255, 230));
    p.drawRoundedRect(box, 3, 3);
    p.setPen(palette::rulerInk);
    p.drawText(box, Qt::AlignCenter, text);
    p.restore();
}

// @impl 0f87-6b19-e83a-3cd4
std::string Viewer::frameAt(QPointF s) const
{
    // The overlay, then the origin reference on the drawing: its point,
    // then its arms.
    if (std::string axis = axisAt(s); !axis.empty())
        return "frame:" + axis;
    QPointF o = toScreen({0, 0});
    if (plane::distance(s, o) < 6)
        return "frame:origin";
    if (distanceToSegment(s, o, o + QPointF(kOriginArm, 0)) < 4)
        return "frame:x-axis";
    if (distanceToSegment(s, o, o - QPointF(0, kOriginArm)) < 4)
        return "frame:y-axis";
    return std::string();
}

QColor Viewer::frameColor(const std::string &id) const
{
    bool hot = hoverId_ == id;
    for (const Picked &k : picked_)
        hot = hot || k.id == id;
    if (hot)
        return palette::hover;
    if (core_.selected(id))
        return palette::selected;
    return ViewSettings::current().frame;
}

std::string Viewer::axisAt(QPointF s) const
{
    QPointF o(kRuler + kAxisInset, height() - kAxisInset);
    if (distanceToSegment(s, o, o + QPointF(kAxisArm, 0)) < 5)
        return "x-axis";
    if (distanceToSegment(s, o, o - QPointF(0, kAxisArm)) < 5)
        return "y-axis";
    return std::string();
}

// @impl 0f87-6b19-e19a-543b
void Viewer::drawAxisOverlay(QPainter &p)
{
    // The axes, fixed in the corner: a tool that takes a line takes
    // one of them there, without panning to the origin.
    QPointF o(kRuler + kAxisInset, height() - kAxisInset);
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    for (const char *axis : {"x-axis", "y-axis"}) {
        bool x = axis[0] == 'x';
        QColor c = frameColor(std::string("frame:") + axis);
        bool hot = c != ViewSettings::current().frame;
        p.setPen(QPen(c, hot ? 2.5 : 1.5));
        p.setBrush(c);
        QPointF tip = o + (x ? QPointF(kAxisArm, 0) : QPointF(0, -kAxisArm));
        p.drawLine(o, tip);
        QPointF u = x ? QPointF(1, 0) : QPointF(0, -1), v(-u.y(), u.x());
        p.drawPolygon(
            QPolygonF({tip + u * 2, tip - u * 5 + v * 3, tip - u * 5 - v * 3}));
        p.drawText(tip + (x ? QPointF(4, 4) : QPointF(-3, -5)), x ? "x" : "y");
    }
    p.restore();
}
