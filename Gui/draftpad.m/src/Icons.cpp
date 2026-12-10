// Icons drawn in code, so that they scale and need no image files: each
// is drawn in a 24 by 24 box, then rendered at the sizes Qt asks for.
#include "Icons.h"

#include "Palette.h"

#include <QPainter>
#include <QPainterPath>
#include <QPixmap>

#include <cmath>
#include <functional>
#include <map>

namespace {

using Draw = std::function<void(QPainter &, const QColor &)>;

void dot(QPainter &p, QPointF at, double r = 1.8)
{
    p.save();
    p.setBrush(p.pen().color());
    p.setPen(Qt::NoPen);
    p.drawEllipse(at, r, r);
    p.restore();
}

void arrowHead(QPainter &p, QPointF tip, QPointF from)
{
    QPointF d = tip - from;
    double n = std::hypot(d.x(), d.y());
    if (n < 1e-9)
        return;
    QPointF u = d / n, v(-u.y(), u.x());
    p.save();
    p.setBrush(p.pen().color());
    p.setPen(Qt::NoPen);
    p.drawPolygon(
        QPolygonF({tip, tip - u * 4 + v * 1.8, tip - u * 4 - v * 1.8}));
    p.restore();
}

/// A dimension line from a to b with arrows both ends.
void dimension(QPainter &p, QPointF a, QPointF b)
{
    p.drawLine(a, b);
    arrowHead(p, a, b);
    arrowHead(p, b, a);
}

void letter(QPainter &p, QRectF box, const QString &t, int px = 11)
{
    QFont f = p.font();
    f.setPixelSize(px);
    f.setBold(true);
    p.setFont(f);
    p.drawText(box, Qt::AlignCenter, t);
}

void angleShape(QPainter &p)
{
    p.drawLine(QPointF(4, 20), QPointF(21, 20));
    p.drawLine(QPointF(4, 20), QPointF(17, 6));
    QPainterPath arc;
    arc.arcMoveTo(QRectF(-7, 9, 22, 22), 0);
    arc.arcTo(QRectF(-7, 9, 22, 22), 0, 47);
    p.drawPath(arc);
}

const std::map<QString, Draw> &drawings()
{
    static const std::map<QString, Draw> d = {
        {"select",
         [](QPainter &p, const QColor &c) {
             // The selection arrow.
             QPolygonF arrow({QPointF(6, 3), QPointF(6, 19), QPointF(10, 15),
                              QPointF(13, 21), QPointF(15.5, 20),
                              QPointF(12.5, 14), QPointF(18, 14)});
             p.setBrush(c);
             p.drawPolygon(arrow);
         }},
        {"origin",
         [](QPainter &p, const QColor &) {
             p.drawLine(QPointF(6, 18), QPointF(20, 18));
             p.drawLine(QPointF(6, 18), QPointF(6, 4));
             dot(p, {6, 18}, 2.6);
         }},
        {"axis",
         [](QPainter &p, const QColor &) {
             p.drawLine(QPointF(3, 12), QPointF(20, 12));
             arrowHead(p, QPointF(22, 12), QPointF(3, 12));
         }},
        {"point",
         [](QPainter &p, const QColor &) {
             p.drawLine(QPointF(7, 7), QPointF(17, 17));
             p.drawLine(QPointF(7, 17), QPointF(17, 7));
         }},
        {"line",
         [](QPainter &p, const QColor &) {
             p.drawLine(QPointF(4, 19), QPointF(20, 5));
             dot(p, {4, 19});
             dot(p, {20, 5});
         }},
        {"circle",
         [](QPainter &p, const QColor &) {
             p.drawEllipse(QPointF(12, 12), 8, 8);
             dot(p, {12, 12}, 1.3);
         }},
        {"arc",
         [](QPainter &p, const QColor &) {
             QPainterPath a;
             a.arcMoveTo(QRectF(4, 6, 16, 16), 0);
             a.arcTo(QRectF(4, 6, 16, 16), 0, 180);
             p.drawPath(a);
             dot(p, {12, 14}, 1.3);
         }},
        {"guide",
         [](QPainter &p, const QColor &) {
             QPen pen = p.pen();
             pen.setColor(palette::guide);
             pen.setStyle(Qt::DashLine);
             p.setPen(pen);
             p.drawLine(QPointF(2, 12), QPointF(22, 12));
             p.drawLine(QPointF(12, 2), QPointF(12, 22));
         }},
        {"polyline",
         [](QPainter &p, const QColor &) {
             p.drawPolyline(QPolygonF({QPointF(3, 19), QPointF(9, 6),
                                       QPointF(15, 17), QPointF(21, 5)}));
         }},
        {"text",
         [](QPainter &p, const QColor &) {
             letter(p, QRectF(2, 2, 20, 20), "T", 16);
         }},
        {"coincident",
         [](QPainter &p, const QColor &) {
             p.drawLine(QPointF(3, 19), QPointF(12, 12));
             p.drawLine(QPointF(12, 12), QPointF(21, 16));
             dot(p, {12, 12}, 3);
         }},
        {"parallel",
         [](QPainter &p, const QColor &) {
             p.drawLine(QPointF(5, 20), QPointF(13, 4));
             p.drawLine(QPointF(11, 20), QPointF(19, 4));
         }},
        {"orthogonal",
         [](QPainter &p, const QColor &) {
             p.drawLine(QPointF(4, 19), QPointF(20, 19));
             p.drawLine(QPointF(12, 19), QPointF(12, 4));
             p.drawRect(QRectF(12, 15, 4, 4));
         }},
        {"horizontal",
         [](QPainter &p, const QColor &) {
             p.drawLine(QPointF(3, 18), QPointF(21, 18));
             letter(p, QRectF(2, 1, 20, 14), "H");
         }},
        {"vertical",
         [](QPainter &p, const QColor &) {
             p.drawLine(QPointF(6, 3), QPointF(6, 21));
             letter(p, QRectF(8, 2, 14, 20), "V");
         }},
        {"tangent",
         [](QPainter &p, const QColor &) {
             p.drawEllipse(QPointF(12, 14), 6, 6);
             p.drawLine(QPointF(2, 8), QPointF(22, 8));
         }},
        {"angle", [](QPainter &p, const QColor &) { angleShape(p); }},
        {"distance",
         [](QPainter &p, const QColor &) {
             dot(p, {4, 20});
             dot(p, {20, 8});
             dimension(p, QPointF(6, 13), QPointF(18, 4));
         }},
        {"dx",
         [](QPainter &p, const QColor &) {
             p.drawLine(QPointF(4, 21), QPointF(4, 6));
             p.drawLine(QPointF(20, 21), QPointF(20, 6));
             dimension(p, QPointF(4, 9), QPointF(20, 9));
         }},
        {"dy",
         [](QPainter &p, const QColor &) {
             p.drawLine(QPointF(3, 4), QPointF(18, 4));
             p.drawLine(QPointF(3, 20), QPointF(18, 20));
             dimension(p, QPointF(15, 4), QPointF(15, 20));
         }},
        {"length",
         [](QPainter &p, const QColor &) {
             p.drawLine(QPointF(3, 19), QPointF(21, 19));
             dimension(p, QPointF(3, 11), QPointF(21, 11));
         }},
        {"curveParameter",
         [](QPainter &p, const QColor &) {
             QPainterPath c;
             c.moveTo(3, 19);
             c.cubicTo(8, 2, 16, 24, 21, 6);
             p.drawPath(c);
             dot(p, {12, 13}, 2.5);
         }},
        {"fixed",
         [](QPainter &p, const QColor &) {
             dot(p, {12, 6}, 2.5);
             p.drawPolygon(QPolygonF({QPointF(12, 8), QPointF(6, 16),
                                      QPointF(18, 16)}));
             for (int x = 6; x <= 18; x += 4)
                 p.drawLine(QPointF(x, 16), QPointF(x - 3, 21));
         }},
        {"symmetric",
         [](QPainter &p, const QColor &) {
             QPen pen = p.pen();
             p.setPen(QPen(pen.color(), 1, Qt::DashLine));
             p.drawLine(QPointF(12, 2), QPointF(12, 22));
             p.setPen(pen);
             dot(p, {5, 12}, 2.3);
             dot(p, {19, 12}, 2.3);
         }},
        {"xy",
         [](QPainter &p, const QColor &) {
             p.drawLine(QPointF(3, 21), QPointF(7, 17));
             p.drawLine(QPointF(3, 17), QPointF(7, 21));
             p.drawLine(QPointF(7, 17), QPointF(11, 13));
             letter(p, QRectF(8, 1, 16, 12), "xy", 9);
         }},
        // The geometric operations.
        {"split",
         [](QPainter &p, const QColor &) {
             p.drawLine(QPointF(3, 17), QPointF(10, 13));
             p.drawLine(QPointF(14, 11), QPointF(21, 7));
             dot(p, {10, 13});
             dot(p, {14, 11});
         }},
        {"cut",
         [](QPainter &p, const QColor &c) {
             p.drawLine(QPointF(3, 14), QPointF(10, 14));
             p.drawLine(QPointF(14, 14), QPointF(21, 14));
             QColor faint = c;
             faint.setAlpha(120);
             p.setPen(QPen(faint, 1.4, Qt::DashLine));
             p.drawLine(QPointF(12, 3), QPointF(12, 21));
         }},
        {"relimit",
         [](QPainter &p, const QColor &c) {
             p.drawLine(QPointF(3, 14), QPointF(12, 14));
             p.drawLine(QPointF(12, 4), QPointF(12, 21));
             QColor faint = c;
             faint.setAlpha(90);
             p.setPen(QPen(faint, 1.4, Qt::DotLine));
             p.drawLine(QPointF(13, 14), QPointF(21, 14));
         }},
        {"symmetry",
         [](QPainter &p, const QColor &c) {
             QPen pen = p.pen();
             p.setPen(QPen(c, 1, Qt::DashLine));
             p.drawLine(QPointF(12, 2), QPointF(12, 22));
             p.setPen(pen);
             p.drawPolygon(QPolygonF({QPointF(9, 6), QPointF(9, 18),
                                      QPointF(3, 18)}));
             p.drawPolygon(QPolygonF({QPointF(15, 6), QPointF(15, 18),
                                      QPointF(21, 18)}));
         }},
        {"duplicate",
         [](QPainter &p, const QColor &) {
             p.drawRect(QRectF(3, 3, 12, 12));
             p.drawRect(QRectF(9, 9, 12, 12));
         }},
        // The tabs and layers.
        {"add",
         [](QPainter &p, const QColor &) {
             p.drawLine(QPointF(12, 5), QPointF(12, 19));
             p.drawLine(QPointF(5, 12), QPointF(19, 12));
         }},
        {"trash",
         [](QPainter &p, const QColor &) {
             p.drawLine(QPointF(4, 7), QPointF(20, 7));
             p.drawLine(QPointF(10, 11), QPointF(10, 17));
             p.drawLine(QPointF(14, 11), QPointF(14, 17));
             p.drawPolyline(QPolygonF({QPointF(5, 7), QPointF(6, 19),
                                       QPointF(7, 20), QPointF(17, 20),
                                       QPointF(18, 19), QPointF(19, 7)}));
             p.drawPolyline(QPolygonF({QPointF(9, 7), QPointF(9, 4),
                                       QPointF(15, 4), QPointF(15, 7)}));
         }},
        {"eye",
         [](QPainter &p, const QColor &) {
             QPainterPath eye;
             eye.moveTo(3, 12);
             eye.quadTo(12, 3, 21, 12);
             eye.quadTo(12, 21, 3, 12);
             p.drawPath(eye);
             p.drawEllipse(QPointF(12, 12), 2.5, 2.5);
         }},
        {"eyeOff",
         [](QPainter &p, const QColor &c) {
             QColor faint = c;
             faint.setAlpha(110);
             p.setPen(QPen(faint, 1.6, Qt::SolidLine, Qt::RoundCap));
             QPainterPath eye;
             eye.moveTo(3, 12);
             eye.quadTo(12, 3, 21, 12);
             eye.quadTo(12, 21, 3, 12);
             p.drawPath(eye);
             p.drawLine(QPointF(4, 4), QPointF(20, 20));
         }},
        {"tab",
         [](QPainter &p, const QColor &) {
             p.drawPolyline(QPolygonF({QPointF(3, 19), QPointF(3, 5),
                                       QPointF(10, 5), QPointF(12, 8),
                                       QPointF(21, 8), QPointF(21, 19),
                                       QPointF(3, 19)}));
         }},
        {"layer",
         [](QPainter &p, const QColor &) {
             p.drawPolygon(QPolygonF({QPointF(12, 4), QPointF(20, 8),
                                      QPointF(12, 12), QPointF(4, 8)}));
             p.drawPolyline(QPolygonF({QPointF(4, 12), QPointF(12, 16),
                                       QPointF(20, 12)}));
             p.drawPolyline(QPolygonF({QPointF(4, 16), QPointF(12, 20),
                                       QPointF(20, 16)}));
         }},
    };
    return d;
}

QPixmap render(const QString &key, const QColor &color, int size)
{
    const qreal ratio = 2;
    QPixmap pm(QSize(size, size) * ratio);
    pm.setDevicePixelRatio(ratio);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(size / 24.0, size / 24.0);
    p.setPen(QPen(color, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    auto it = drawings().find(key);
    if (it != drawings().end())
        it->second(p, color);
    else
        letter(p, QRectF(2, 2, 20, 20), key.left(2));
    return pm;
}

} // namespace

// @impl 0f87-6b19-dcd4-a891
QIcon dpIcon(const QString &k, IconStyle style)
{
    // The annotation tools draw as the type they make.
    static const std::map<QString, QString> same = {
        {"lengthNote", "length"}, {"angleNote", "angle"}};
    QString key = same.count(k) ? same.at(k) : k;
    QColor color = style == IconStyle::Constraint   ? palette::constraint
                   : style == IconStyle::Full       ? palette::full
                   : style == IconStyle::Over       ? palette::over
                   : style == IconStyle::Frame      ? palette::frame
                   : style == IconStyle::Annotation ? palette::annotation
                                                    : palette::geometry;
    QIcon icon;
    for (int size : {16, 24, 32})
        icon.addPixmap(render(key, color, size));
    return icon;
}

IconStyle iconStyleOf(const QString &role)
{
    return role == "constraint"   ? IconStyle::Constraint
           : role == "annotation" ? IconStyle::Annotation
                                  : IconStyle::Geometry;
}
