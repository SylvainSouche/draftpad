// What the viewer draws over the drawing, fixed on the screen: the
// rulers along its top and left edges, from which guides are dragged,
// and the x-y axis overlay in its lower-left corner.
#include "Viewer.h"

#include <QFontMetricsF>
#include <QPainter>

#include <cmath>

namespace {

const QColor kRulerBack(0xe8, 0xe8, 0xe8);
const QColor kRulerInk(0x50, 0x50, 0x50);
const QColor kGuideColor(0x7a, 0x9c, 0xc0);
const QColor kAxis(0xd0, 0x20, 0x20);
const QColor kHover(0x1e, 0x6f, 0xd9);

/// The overlay's origin and arm length, in pixels from the lower-left
/// corner.
constexpr double kAxisInset = 34, kAxisArm = 38;

QString tickText(double v)
{
    QString t = QString::number(v, 'f', 6);
    while (t.contains('.') && (t.endsWith('0') || t.endsWith('.')))
        t.chop(1);
    return t == "-0" ? "0" : t;
}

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

double distanceToSegment(QPointF p, QPointF a, QPointF b)
{
    QPointF d = b - a;
    double t = ((p - a).x() * d.x() + (p - a).y() * d.y()) /
               (d.x() * d.x() + d.y() * d.y());
    t = std::clamp(t, 0.0, 1.0);
    QPointF q = a + d * t - p;
    return std::hypot(q.x(), q.y());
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
    p.fillRect(QRectF(0, 0, w, kRuler), kRulerBack);
    p.fillRect(QRectF(0, 0, kRuler, h), kRulerBack);
    p.setPen(kRulerInk);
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
            p.drawText(QPointF(sx + 2, 9), tickText(std::round(x / step) *
                                                    step));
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
            p.drawText(QPointF(0, 0), tickText(std::round(y / step) * step));
            p.restore();
        }
    }
    // Where the mouse is, on both.
    if (!inRuler(mouse_) || gesture_ == Gesture::Ruler) {
        p.setPen(kHover);
        p.drawLine(QPointF(mouse_.x(), 0), QPointF(mouse_.x(), kRuler));
        p.drawLine(QPointF(0, mouse_.y()), QPointF(kRuler, mouse_.y()));
    }
    p.fillRect(QRectF(0, 0, kRuler, kRuler), kRulerBack);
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
    p.setPen(QPen(kGuideColor, 1.5, Qt::DashLine));
    if (guideVertical_)
        p.drawLine(QPointF(at.x(), 0), QPointF(at.x(), height()));
    else
        p.drawLine(QPointF(0, at.y()), QPointF(width(), at.y()));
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
    if (std::hypot((s - o).x(), (s - o).y()) < 6)
        return "frame:origin";
    if (distanceToSegment(s, o, o + QPointF(40, 0)) < 4)
        return "frame:x-axis";
    if (distanceToSegment(s, o, o - QPointF(0, 40)) < 4)
        return "frame:y-axis";
    return std::string();
}

QColor Viewer::frameColor(const std::string &id) const
{
    bool hot = hoverId_ == id;
    for (const Picked &k : picked_)
        hot = hot || k.id == id;
    if (hot)
        return kHover;
    if (core_.selected(id))
        return QColor(0x8e, 0x44, 0xad);
    return kAxis;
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
        bool hot = c != kAxis;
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
