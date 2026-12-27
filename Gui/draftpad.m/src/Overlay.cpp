// What the viewer draws over the drawing, fixed on the screen: the
// rulers along its top and left edges, from which guides are dragged,
// and the x-y axis overlay in its lower-left corner.
#include "Viewer.h"

#include "Graphics.h"
#include "Palette.h"
#include "Plane.h"
#include "Settings.h"

#include <QFontMetricsF>
#include <QPainter>

#include <algorithm>
#include <cmath>

namespace {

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

// @impl 0f87-6b19-e19a-87dc
void Viewer::drawRulers(QPainter &p)
{
    using marks::kRuler;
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
    double step = tickStep(port().scale()), minor = step / 5;
    // The top ruler: x.
    QPointF left = port().toWorld({kRuler, 0}), right = port().toWorld({w, 0});
    for (double x = std::floor(left.x() / minor) * minor; x <= right.x();
         x += minor) {
        double sx = port().toScreen({x, 0}).x();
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
    QPointF top = port().toWorld({0, kRuler}), bottom = port().toWorld({0, h});
    for (double y = std::floor(bottom.y() / minor) * minor; y <= top.y();
         y += minor) {
        double sy = port().toScreen({0, y}).y();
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
    if (!marks::inRuler(now().mouse) || now().gesture == Gesture::Ruler) {
        p.setPen(palette::hover);
        const QPointF at = now().mouse;
        p.drawLine(QPointF(at.x(), 0), QPointF(at.x(), kRuler));
        p.drawLine(QPointF(0, at.y()), QPointF(kRuler, at.y()));
    }
    p.fillRect(QRectF(0, 0, kRuler, kRuler), palette::rulerBack);
    p.restore();
}

// @impl 0f87-6b19-e19a-87dc
void Viewer::drawGuidePreview(QPainter &p)
{
    // The guide a drag from a ruler would drop, dashed, once the mouse
    // has left the ruler.
    if (now().gesture != Gesture::Ruler || marks::inRuler(now().mouse))
        return;
    QPointF at = port().toScreen(tools_.leaderAt(now().mouse));
    p.save();
    const EntityStyle look = defaultStyle(Entity::Guide);
    p.setPen(QPen(look.color, look.width + 0.5,
                  graphics::penStyle(look.line)));
    if (now().guideVertical)
        p.drawLine(QPointF(at.x(), 0), QPointF(at.x(), height()));
    else
        p.drawLine(QPointF(0, at.y()), QPointF(width(), at.y()));
    p.restore();
}

void Viewer::drawGuideValue(QPainter &p)
{
    auto g = tools_.movingGuide();
    if (!g)
        return;
    const bool vertical = g->first;
    const double value = g->second;
    QString text = tools_.guideValueText();
    // Beside the line, at the mouse: right of a vertical guide, above a
    // horizontal one.
    QPointF line =
        port().toScreen(vertical ? QPointF(value, 0) : QPointF(0, value));
    QPointF at = vertical ? QPointF(line.x() + 8, now().mouse.y() - 8)
                          : QPointF(now().mouse.x() + 8, line.y() - 8);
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

// @impl 0f87-6b19-e19a-543b
void Viewer::drawAxisOverlay(QPainter &p)
{
    // The axes, fixed in the corner: a tool that takes a line takes
    // one of them there, without panning to the origin.
    const QPointF o = marks::axisOrigin(height());
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    for (const char *axis : {"x-axis", "y-axis"}) {
        bool x = axis[0] == 'x';
        QColor c = frameColor(std::string("frame:") + axis);
        bool hot = c != ViewSettings::current().frame;
        p.setPen(QPen(c, hot ? 2.5 : 1.5));
        p.setBrush(c);
        const double arm = marks::kAxisArm;
        const QPointF tip = o + (x ? QPointF(arm, 0) : QPointF(0, -arm));
        p.drawLine(o, tip);
        QPointF u = x ? QPointF(1, 0) : QPointF(0, -1), v(-u.y(), u.x());
        p.drawPolygon(
            QPolygonF({tip + u * 2, tip - u * 5 + v * 3, tip - u * 5 - v * 3}));
        p.drawText(tip + (x ? QPointF(4, 4) : QPointF(-3, -5)), x ? "x" : "y");
    }
    p.restore();
}
