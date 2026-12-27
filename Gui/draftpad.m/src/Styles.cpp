// The styles of the kinds of entity, on the screen and in print: the
// built-in look, and what is saved over it.
#include "Styles.h"

#include "Core.h"
#include "Graphics.h"
#include "Palette.h"
#include "StyleFields.h"

#include <QPainter>
#include <QPalette>
#include <QPixmap>
#include <QSettings>

#include <algorithm>
#include <cmath>

using namespace styling;

// @impl 0f87-6b22-5a9a-6a83
Styles::Styles()
{
    auto set = [](std::array<EntityStyle, kEntities> &in, Entity e,
                  const QColor &color, const char *line, double width,
                  double size = 0) {
        in[std::size_t(e)] = {color, line, width, "cross", size, {}, 0, {}};
    };
    for (Entity e : {Entity::Line, Entity::Circle, Entity::Arc}) {
        set(screen, e, palette::geometry, "solid", 1.5);
        set(print, e, Qt::black, "solid", 0.53);
    }
    set(screen, Entity::Point, palette::geometry, "solid", 1.5, 8);
    set(print, Entity::Point, Qt::black, "solid", 0.53, 2.82);
    // @impl 0f87-6b22-88ef-7110
    set(screen, Entity::Wall, palette::geometry, "solid", 1.5);
    set(print, Entity::Wall, Qt::black, "solid", 0.53);
    screen[std::size_t(Entity::Wall)].fill = QColor(0xd3, 0xd7, 0xde);
    print[std::size_t(Entity::Wall)].fill = QColor(0xd9, 0xd9, 0xd9);
    // @impl 0f87-6b23-d30e-854b
    for (Entity e : {Entity::Door, Entity::Window}) {
        set(screen, e, palette::geometry, "solid", 1);
        set(print, e, Qt::black, "solid", 0.35);
    }
    set(screen, Entity::Construction, palette::construction, "dash", 1.5);
    set(print, Entity::Construction, QColor(Qt::gray), "dash", 0.53);
    set(screen, Entity::Guide, palette::guide, "dash", 1);
    set(print, Entity::Guide, palette::guide, "dash", 0.35);
    set(screen, Entity::Annotation, palette::annotation, "solid", 1.2);
    set(screen, Entity::Constraint, palette::constraint, "solid", 1.2);
    set(screen, Entity::ConstraintFull, palette::full, "solid", 1.2);
    set(screen, Entity::ConstraintOver, palette::over, "solid", 1.2);
    for (Entity e : {Entity::Annotation, Entity::Constraint,
                     Entity::ConstraintFull, Entity::ConstraintOver})
        set(print, e, Qt::black, "solid", 0.42);
}

Styles &Styles::current()
{
    static Styles s;
    return s;
}

StyleFields fieldsOf(Medium m, Entity e)
{
    StyleFields f;
    switch (e) {
    case Entity::Point:
        f.line = f.point = f.text = true;
        break;
    case Entity::Line:
    case Entity::Circle:
    case Entity::Arc:
    case Entity::Door:
    case Entity::Window:
    case Entity::Construction:
        f.line = f.pattern = true;
        break;
    case Entity::Wall:
        f.line = f.pattern = f.fill = true;
        break;
    case Entity::Guide:
        f.line = f.pattern = true;
        f.shown = m == Medium::Screen;
        break;
    case Entity::Annotation:
    case Entity::Constraint:
        f.line = f.pattern = f.text = true;
        break;
    case Entity::ConstraintFull:
    case Entity::ConstraintOver:
        f.shown = m == Medium::Screen;
        break;
    }
    return f;
}

Entity entityOf(const Shape &s)
{
    if (s.kind == Shape::Kind::Guide)
        return Entity::Guide;
    // @impl 0f87-6b22-88ef-7110
    if (s.isOpening() && s.prop("kind") != "opening")
        return s.prop("kind") == "door" ? Entity::Door : Entity::Window;
    if (s.isWall() || s.isOpening() || s.face)
        return Entity::Wall;
    if (s.construction || s.axis)
        return Entity::Construction;
    switch (s.kind) {
    case Shape::Kind::Point:
        return Entity::Point;
    case Shape::Kind::Circle:
        return Entity::Circle;
    case Shape::Kind::Arc:
        return Entity::Arc;
    default:
        return Entity::Line;
    }
}

void Styles::load()
{
    QSettings q;
    *this = Styles();
    for (Medium m : {Medium::Screen, Medium::Print})
        for (std::size_t i = 0; i < kEntities; ++i) {
            EntityStyle &s = of(m)[i];
            const StyleFields f = fieldsOf(m, Entity(i));
            const QString at =
                QString("styles/%1/%2/").arg(mediumKey(m), kNames[i].key);
            // What was not saved, or makes no sense, stays built in.
            auto number = [&](const char *key, double &v, const Range &r) {
                bool ok = false;
                const double saved = q.value(at + key).toDouble(&ok);
                if (ok && std::isfinite(saved) && saved > 0)
                    v = std::clamp(saved, r.least, r.most);
            };
            const QColor c(q.value(at + "color").toString());
            if (c.isValid())
                s.color = c;
            const QColor fill(q.value(at + "fill").toString());
            if (f.fill && fill.isValid())
                s.fill = fill;
            const QString line = q.value(at + "line").toString();
            if (offered(graphics::lineChoices(), line))
                s.line = line;
            const QString point = q.value(at + "point").toString();
            if (offered(graphics::pointChoices(), point))
                s.point = point;
            number("width", s.width, widthRange(m));
            if (f.point)
                number("size", s.size, sizeRange(m));
            if (f.text) {
                // One that is not installed stays: Qt draws another.
                s.font = q.value(at + "font").toString();
                number("text", s.text, textRange(m));
            }
        }
}

void Styles::save() const
{
    QSettings q;
    const Styles d;
    q.remove("styles");
    for (Medium m : {Medium::Screen, Medium::Print})
        for (std::size_t i = 0; i < kEntities; ++i) {
            const EntityStyle &s = of(m, Entity(i)), &was = d.of(m, Entity(i));
            const QString at =
                QString("styles/%1/%2/").arg(mediumKey(m), kNames[i].key);
            if (s.color != was.color)
                q.setValue(at + "color", s.color.name());
            if (s.fill != was.fill)
                q.setValue(at + "fill", s.fill.name());
            if (s.line != was.line)
                q.setValue(at + "line", s.line);
            if (s.width != was.width)
                q.setValue(at + "width", s.width);
            if (s.point != was.point)
                q.setValue(at + "point", s.point);
            if (s.size != was.size)
                q.setValue(at + "size", s.size);
            if (s.font != was.font)
                q.setValue(at + "font", s.font);
            if (s.text != was.text)
                q.setValue(at + "text", s.text);
        }
}

namespace graphics {

// @impl 0f87-6b1c-26e7-7408
const Choices &lineChoices()
{
    static const Choices v = {
        {"", QT_TRANSLATE_NOOP("MainWindow", "default")},
        {"solid", QT_TRANSLATE_NOOP("MainWindow", "solid")},
        {"dash", QT_TRANSLATE_NOOP("MainWindow", "dash")},
        {"dot", QT_TRANSLATE_NOOP("MainWindow", "dot")},
        {"dash-dot", QT_TRANSLATE_NOOP("MainWindow", "dash-dot")},
        {"dash-dot-dot", QT_TRANSLATE_NOOP("MainWindow", "dash-dot-dot")}};
    return v;
}

const Choices &pointChoices()
{
    static const Choices v = {
        {"", QT_TRANSLATE_NOOP("MainWindow", "default")},
        {"cross", QT_TRANSLATE_NOOP("MainWindow", "cross")},
        {"plus", QT_TRANSLATE_NOOP("MainWindow", "plus")},
        {"dot", QT_TRANSLATE_NOOP("MainWindow", "small dot")},
        {"big-dot", QT_TRANSLATE_NOOP("MainWindow", "big dot")},
        {"circle", QT_TRANSLATE_NOOP("MainWindow", "circle")},
        {"square", QT_TRANSLATE_NOOP("MainWindow", "square")},
        {"svg", QT_TRANSLATE_NOOP("MainWindow", "symbol...")}};
    return v;
}

QIcon choiceIcon(bool point, const QString &value)
{
    const qreal ratio = 2;
    QPixmap pix(QSize(point ? 16 : 36, 16) * ratio);
    pix.setDevicePixelRatio(ratio);
    pix.fill(Qt::transparent);
    QPainter p(&pix);
    p.setRenderHint(QPainter::Antialiasing);
    const QColor ink = QPalette().color(QPalette::Text);
    if (point) {
        graphics::drawPoint(p, {8, 8}, value, 10, ink, 1.5);
    } else {
        p.setPen(QPen(ink, 1.5, graphics::penStyle(value)));
        p.drawLine(QPointF(2, 8), QPointF(34, 8));
    }
    return QIcon(pix);
}

// @impl 0f87-6b22-5a9a-6a83
QFont textFont(const EntityStyle &s, const QFont &base)
{
    QFont f = base;
    if (!s.font.isEmpty())
        f.setFamily(s.font);
    if (s.text > 0)
        f.setPixelSize(std::max(1, int(std::lround(s.text))));
    return f;
}

} // namespace graphics
