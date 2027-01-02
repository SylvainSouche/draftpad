// Icons drawn in code, so that they scale and need no image files: each
// is drawn in a 24 by 24 box, then rendered at the sizes Qt asks for.
#include "Icons.h"

#include "Palette.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>

#include <cctype>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <numbers>
#include <functional>
#include <map>
#include <utility>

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
        // @impl 0f87-6b22-5a9a-6a83
        {"styles", // lines of several widths and patterns
         [](QPainter &p, const QColor &) {
             QPen pen = p.pen();
             const double width = pen.widthF();
             pen.setWidthF(2 * width);
             p.setPen(pen);
             p.drawLine(QPointF(4, 6), QPointF(20, 6));
             pen.setWidthF(width);
             p.setPen(pen);
             p.drawLine(QPointF(4, 12), QPointF(20, 12));
             for (double x : {4.0, 10.0, 16.0})
                 p.drawLine(QPointF(x, 18), QPointF(x + 3.5, 18));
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
        // @impl 0f87-6b20-1a37-2adf
        {"collinear",
         [](QPainter &p, const QColor &) {
             p.drawLine(QPointF(2, 21), QPointF(9, 14));
             p.drawLine(QPointF(15, 8), QPointF(22, 1));
             dot(p, {12, 11}, 1.5);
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
        // @impl 0f87-6b22-88ef-7110
        {"wall", // two walls meeting, the line dashed between the faces
         [](QPainter &p, const QColor &c) {
             p.drawPolyline(QPolygonF({QPointF(3, 5), QPointF(20, 5),
                                       QPointF(20, 21)}));
             p.drawPolyline(QPolygonF({QPointF(3, 13), QPointF(12, 13),
                                       QPointF(12, 21)}));
             QColor faint = c;
             faint.setAlpha(120);
             p.setPen(QPen(faint, 1.2, Qt::DashLine));
             p.drawPolyline(QPolygonF({QPointF(3, 9), QPointF(16, 9),
                                       QPointF(16, 21)}));
         }},
        // @impl 0f87-6b23-d30e-854b
        {"opening", // a wall, and the gap in it
         [](QPainter &p, const QColor &) {
             p.drawRect(QRectF(2, 8, 5, 8));
             p.drawRect(QRectF(17, 8, 5, 8));
         }},
        {"door", // its leaf open, and the arc it swings
         [](QPainter &p, const QColor &) {
             p.drawPolyline(QPolygonF({QPointF(2, 17), QPointF(6, 17),
                                       QPointF(6, 5)}));
             p.drawLine(QPointF(18, 17), QPointF(22, 17));
             p.drawArc(QRectF(-6, 5, 24, 24), 0, 90 * 16);
         }},
        {"window", // the wall's two faces, the glass between
         [](QPainter &p, const QColor &) {
             p.drawRect(QRectF(3, 8, 18, 8));
             p.drawLine(QPointF(3, 12), QPointF(21, 12));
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
    };
    return d;
}

/// An SVG arc from a to b as cubic Bézier curves (SVG 1.1, F.6.5).
void arcTo(QPainterPath &path, QPointF a, QPointF b, double rx, double ry,
           double phi, bool large, bool sweep)
{
    if (rx == 0 || ry == 0 || a == b) {
        path.lineTo(b);
        return;
    }
    double cp = std::cos(phi), sp = std::sin(phi);
    double dx = (a.x() - b.x()) / 2, dy = (a.y() - b.y()) / 2;
    double x1 = cp * dx + sp * dy, y1 = -sp * dx + cp * dy;
    double scale = x1 * x1 / (rx * rx) + y1 * y1 / (ry * ry);
    if (scale > 1) {
        rx *= std::sqrt(scale);
        ry *= std::sqrt(scale);
    }
    double num = rx * rx * ry * ry - rx * rx * y1 * y1 - ry * ry * x1 * x1;
    double den = rx * rx * y1 * y1 + ry * ry * x1 * x1;
    double k = std::sqrt(std::max(0.0, num / den));
    if (large == sweep)
        k = -k;
    double cx1 = k * rx * y1 / ry, cy1 = -k * ry * x1 / rx;
    double cx = cp * cx1 - sp * cy1 + (a.x() + b.x()) / 2;
    double cy = sp * cx1 + cp * cy1 + (a.y() + b.y()) / 2;
    auto angle = [](double ux, double uy, double vx, double vy) {
        return std::atan2(ux * vy - uy * vx, ux * vx + uy * vy);
    };
    double t1 = angle(1, 0, (x1 - cx1) / rx, (y1 - cy1) / ry);
    double dt = angle((x1 - cx1) / rx, (y1 - cy1) / ry, (-x1 - cx1) / rx,
                      (-y1 - cy1) / ry);
    if (!sweep && dt > 0)
        dt -= 2 * std::numbers::pi;
    else if (sweep && dt < 0)
        dt += 2 * std::numbers::pi;
    // At most a quarter turn per curve.
    int n = int(std::ceil(std::abs(dt) / (std::numbers::pi / 2) - 1e-9));
    double step = dt / std::max(n, 1);
    double alpha = 4.0 / 3 * std::tan(step / 4);
    auto on = [&](double t) {
        return QPointF(cx + rx * std::cos(t) * cp - ry * std::sin(t) * sp,
                       cy + rx * std::cos(t) * sp + ry * std::sin(t) * cp);
    };
    auto tangent = [&](double t) {
        return QPointF(-rx * std::sin(t) * cp - ry * std::cos(t) * sp,
                       -rx * std::sin(t) * sp + ry * std::cos(t) * cp);
    };
    for (int i = 0; i < n; ++i) {
        double ta = t1 + i * step, tb = ta + step;
        QPointF p0 = on(ta), p3 = on(tb);
        path.cubicTo(p0 + alpha * tangent(ta), p3 - alpha * tangent(tb),
                     i == n - 1 ? b : p3);
    }
}

QPixmap render(const QString &key, const QColor &color, int size,
               qreal ratio)
{
    QPixmap pm(QSize(size, size) * ratio);
    pm.setDevicePixelRatio(ratio);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(size / 24.0, size / 24.0);
    // The stroke is 1.75 of 24 units; on a plain screen, a whole number
    // of pixels, so that a line is solid, not smeared over two pale ones.
    double width = 1.75;
    if (ratio < 1.5)
        width = std::max(1.0, std::round(width * size / 24.0)) * 24.0 / size;
    p.setPen(QPen(color, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    auto tabler = tablerIcons().find(key);
    auto it = drawings().find(key);
    if (tabler != tablerIcons().end())
        for (const char *d : tabler->second)
            p.drawPath(svgPath(d));
    else if (it != drawings().end())
        it->second(p, color);
    else
        letter(p, QRectF(2, 2, 20, 20), key.left(2));
    return pm;
}

} // namespace

namespace {

/// Reads the path data of an SVG, one command at a time.
class PathReader {
public:
    explicit PathReader(const char *data) : s_(data) {}
    QPainterPath read()
    {
        while (next())
            ;
        return path_;
    }

private:
    bool next();
    bool draw(char command);
    void curve(char command);
    void skip();
    double number();
    bool flag();
    QPointF point();

    const char *s_;
    QPainterPath path_;
    QPointF at_, start_, control_, base_;
    char last_ = 0;
};

void PathReader::skip()
{
    while (*s_ == ' ' || *s_ == ',' || *s_ == '\n' || *s_ == '\t')
        ++s_;
}

// @impl 0f87-6b1b-d5e6-e931
/// A number of the path data, read whatever the locale: strtod takes a
/// French comma for the decimal point, and stopped at ".5", so most
/// icons lost their strokes under a French locale.
double PathReader::number()
{
    skip();
    const char *b = s_, *e = s_;
    auto digits = [&e] {
        while (*e >= '0' && *e <= '9')
            ++e;
    };
    if (*e == '+' || *e == '-')
        ++e;
    const char *mantissa = e;
    digits();
    if (*e == '.') {
        ++e;
        digits();
    }
    bool ok = e > mantissa && !(e == mantissa + 1 && *mantissa == '.');
    if (ok && (*e == 'e' || *e == 'E')) {
        const char *x = e + 1;
        if (*x == '+' || *x == '-')
            ++x;
        if (*x >= '0' && *x <= '9') {
            e = x;
            digits();
        }
    }
    const double v = ok ? QByteArray(b, int(e - b)).toDouble(&ok) : 0.0;
    // Not a number: the path ends here.
    s_ = ok ? e : "";
    return ok ? v : 0.0;
}

/// An arc flag: one digit, which may touch the next number.
bool PathReader::flag()
{
    skip();
    return *s_ && *s_++ == '1';
}

QPointF PathReader::point()
{
    const double x = number();
    const double y = number();
    return base_ + QPointF(x, y);
}

/// Reads and draws a command; false at the end.
bool PathReader::next()
{
    skip();
    if (!*s_)
        return false;
    char c = *s_;
    if (std::isalpha(static_cast<unsigned char>(c)))
        ++s_;
    else // the last command again
        c = last_ == 'M' ? 'L' : last_ == 'm' ? 'l' : last_;
    const bool relative = std::islower(static_cast<unsigned char>(c));
    base_ = relative ? at_ : QPointF();
    if (!draw(char(std::toupper(static_cast<unsigned char>(c)))))
        return false;
    last_ = c;
    return true;
}

bool PathReader::draw(char command)
{
    switch (command) {
    case 'M':
        at_ = start_ = point();
        path_.moveTo(at_);
        return true;
    case 'L':
        at_ = point();
        path_.lineTo(at_);
        return true;
    case 'H':
        at_.setX(number() + base_.x());
        path_.lineTo(at_);
        return true;
    case 'V':
        at_.setY(number() + base_.y());
        path_.lineTo(at_);
        return true;
    case 'C':
    case 'S':
    case 'Q':
    case 'T':
        curve(command);
        return true;
    case 'A': {
        const double rx = std::abs(number()), ry = std::abs(number());
        const double phi = number() * std::numbers::pi / 180;
        const bool large = flag(), sweep = flag();
        const QPointF to = point();
        arcTo(path_, at_, to, rx, ry, phi, large, sweep);
        at_ = to;
        return true;
    }
    case 'Z':
        path_.closeSubpath();
        at_ = start_;
        return true;
    default:
        return false; // not path data
    }
}

/// A Bezier curve, cubic (C, S) or quadratic (Q, T). S and T go on from
/// the curve before: their first control point mirrors its last.
void PathReader::curve(char command)
{
    const bool cubic = command == 'C' || command == 'S';
    QPointF first;
    if (command == 'C' || command == 'Q') {
        first = point();
    } else {
        const char *kin = cubic ? "CcSs" : "QqTt";
        const bool smooth = last_ && std::strchr(kin, last_);
        first = smooth ? 2 * at_ - control_ : at_;
    }
    control_ = cubic ? point() : first;
    at_ = point();
    if (cubic)
        path_.cubicTo(first, control_, at_);
    else
        path_.quadTo(first, at_);
}

} // namespace

// @impl 0f87-6b19-dcd4-a891
QPainterPath svgPath(const char *d)
{
    return PathReader(d).read();
}

namespace {

// @impl 0f87-6b38-fd89-f7e6
/// The icons drawn so far. Each is for every size and screen, so that it
/// is drawn once; they go with the application, as pixmaps must.
std::map<std::pair<QString, IconStyle>, QIcon> &drawnIcons()
{
    static std::map<std::pair<QString, IconStyle>, QIcon> icons;
    static const bool cleared = [] {
        qAddPostRoutine([] { icons.clear(); });
        return true;
    }();
    (void)cleared;
    return icons;
}

QIcon drawIcon(const QString &key, IconStyle style)
{
    QColor color = style == IconStyle::Constraint   ? palette::constraint
                   : style == IconStyle::Full       ? palette::full
                   : style == IconStyle::Over       ? palette::over
                   : style == IconStyle::Frame      ? palette::frame
                   : style == IconStyle::Annotation ? palette::annotation
                                                    : palette::geometry;
    // @impl 0f87-6b1a-e0b2-5aac
    // Each size for plain and Retina screens; the disabled look drawn
    // too, in gray, not left to the style, which can lose thin strokes.
    QIcon icon;
    for (int size : {16, 24, 32})
        for (qreal ratio : {1.0, 2.0}) {
            icon.addPixmap(render(key, color, size, ratio));
            icon.addPixmap(render(key, palette::disabled, size, ratio),
                           QIcon::Disabled);
        }
    return icon;
}

} // namespace

QIcon dpIcon(const QString &k, IconStyle style)
{
    // The annotation tools draw as the type they make.
    static const std::map<QString, QString> same = {
        {"lengthNote", "length"}, {"distanceNote", "distance"},
        {"angleNote", "angle"}};
    const QString key = same.count(k) ? same.at(k) : k;
    QIcon &icon = drawnIcons()[{key, style}];
    if (icon.isNull())
        icon = drawIcon(key, style);
    return icon;
}

QStringList iconNames()
{
    QStringList names;
    for (const auto &[k, d] : drawings())
        names << k;
    for (const auto &[k, d] : tablerIcons())
        if (!names.contains(k))
            names << k;
    names.sort();
    return names;
}

IconStyle iconStyleOf(const QString &role)
{
    return role == "constraint"   ? IconStyle::Constraint
           : role == "annotation" ? IconStyle::Annotation
                                  : IconStyle::Geometry;
}
