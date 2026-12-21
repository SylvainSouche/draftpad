// Walls and their openings: the walls' outline drawn as one, the doors and
// windows in them, the tools, and what they ask.
#include "Walls.h"

#include "Core.h"
#include "Palette.h"
#include "Viewer.h"

#include <dp/Error.h>
#include <dp/Units.h>

#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

using json = nlohmann::json;

namespace walls {

namespace {

double cross(QPointF a, QPointF b) { return a.x() * b.y() - a.y() * b.x(); }
double dot(QPointF a, QPointF b) { return a.x() * b.x() + a.y() * b.y(); }

QString tr(const char *text)
{
    return QCoreApplication::translate("Walls", text);
}

} // namespace

bool inside(const QPolygonF &polygon, QPointF p)
{
    bool in = false;
    for (qsizetype i = 0, n = polygon.size(); i < n; ++i) {
        const QPointF a = polygon[i], b = polygon[(i + 1) % n];
        if ((a.y() > p.y()) != (b.y() > p.y()) &&
            p.x() < a.x() + (b.x() - a.x()) * (p.y() - a.y()) /
                                (b.y() - a.y()))
            in = !in;
    }
    return in;
}

// @impl 0f87-6b22-88ef-7110
std::vector<std::vector<QLineF>> joined(const std::vector<QPolygonF> &walls)
{
    std::vector<QRectF> boxes;
    for (const QPolygonF &w : walls)
        boxes.push_back(w.boundingRect());
    std::vector<std::vector<QLineF>> out(walls.size());
    for (std::size_t i = 0; i < walls.size(); ++i) {
        const double size = std::max(boxes[i].width(), boxes[i].height());
        // Just behind a side: close enough for any wall to be there.
        const double behind = 1e-5 * size;
        const QRectF around =
            boxes[i].adjusted(-behind, -behind, behind, behind);
        std::vector<std::size_t> near;
        for (std::size_t j = 0; j < walls.size(); ++j)
            // (intersects() has no box without a width or a height.)
            if (j != i && boxes[j].left() <= around.right() &&
                boxes[j].right() >= around.left() &&
                boxes[j].top() <= around.bottom() &&
                boxes[j].bottom() >= around.top())
                near.push_back(j);
        const QPolygonF &w = walls[i];
        for (qsizetype k = 0, n = w.size(); k < n; ++k) {
            const QPointF a = w[k], d = w[(k + 1) % n] - a;
            const double len = std::hypot(d.x(), d.y());
            if (len <= 1e-12 * size)
                continue;
            // Where the others' sides meet this one, along it.
            std::vector<double> cuts = {0, 1};
            for (std::size_t j : near) {
                const QPolygonF &o = walls[j];
                for (qsizetype m = 0; m < o.size(); ++m) {
                    const QPointF p = o[m], e = o[(m + 1) % o.size()] - p;
                    if (std::abs(cross(d, p - a)) <= behind * len)
                        cuts.push_back(dot(p - a, d) / (len * len));
                    const double den = cross(d, e);
                    if (std::abs(den) < 1e-12 * len * std::hypot(e.x(), e.y()))
                        continue;
                    const double u = cross(p - a, d) / den;
                    if (u >= 0 && u <= 1)
                        cuts.push_back(cross(p - a, e) / den);
                }
            }
            std::erase_if(cuts, [](double t) { return t < 0 || t > 1; });
            std::sort(cuts.begin(), cuts.end());
            // Outwards: on the right, going round counterclockwise.
            const QPointF out1(d.y() / len * behind, -d.x() / len * behind);
            std::optional<double> from;
            double at = 0;
            auto end = [&] {
                if (from)
                    out[i].push_back({a + d * *from, a + d * at});
                from.reset();
            };
            for (std::size_t c = 1; c < cuts.size(); ++c) {
                if ((cuts[c] - cuts[c - 1]) * len <= behind)
                    continue;
                const QPointF p =
                    a + d * ((cuts[c] + cuts[c - 1]) / 2) + out1;
                const bool hidden = std::any_of(
                    near.begin(), near.end(),
                    [&](std::size_t j) { return inside(walls[j], p); });
                if (hidden)
                    end();
                else if (!from)
                    from = cuts[c - 1];
                at = cuts[c];
            }
            end();
        }
    }
    return out;
}

std::vector<std::pair<QString, QString>> sides()
{
    return {{"center", tr("Centered on the line")},
            {"left", tr("Left of the line")},
            {"right", tr("Right of the line")}};
}

namespace {

/// The end of a dialog that asks for a width: its buttons, OK only for a
/// width that reads as one. Returns whether it was accepted.
bool run(QDialog &dialog, QFormLayout *form, QLineEdit *width,
         const QString &unit)
{
    width->setToolTip(tr("A width, such as 20 cm; without a unit, in the "
                         "drawing's, %1")
                          .arg(unit));
    width->selectAll();
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok |
                                         QDialogButtonBox::Cancel);
    form->addRow(buttons);
    auto check = [&] {
        bool good = false;
        try {
            good = dp::parseValue(width->text().trimmed().toStdString(),
                                  dp::ValueKind::Length,
                                  unit.toStdString()) > 0;
        } catch (const dp::Error &) {
        }
        buttons->button(QDialogButtonBox::Ok)->setEnabled(good);
    };
    check();
    QObject::connect(width, &QLineEdit::textChanged, &dialog, check);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog,
                     &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog,
                     &QDialog::reject);
    return dialog.exec() == QDialog::Accepted;
}

} // namespace

// @impl 0f87-6b22-88ef-7110
std::optional<Settings> ask(QWidget *parent, const Settings &from,
                            const QString &unit)
{
    QDialog dialog(parent);
    dialog.setObjectName("wall");
    dialog.setWindowTitle(tr("Wall"));
    auto *form = new QFormLayout(&dialog);
    auto *width = new QLineEdit(from.width);
    width->setObjectName("wallWidth");
    auto *side = new QComboBox;
    side->setObjectName("wallSide");
    for (const auto &[key, name] : sides())
        side->addItem(name, key);
    side->setCurrentIndex(std::max(0, side->findData(from.side)));
    side->setToolTip(
        tr("Left and right are seen going from the line's start to its "
           "end"));
    form->addRow(tr("Width"), width);
    form->addRow(tr("Position"), side);
    if (!run(dialog, form, width, unit))
        return std::nullopt;
    return Settings{width->text().trimmed(), side->currentData().toString()};
}

// @impl 0f87-6b23-d30e-854b
QString askOpening(QWidget *parent, const std::string &kind,
                   const QString &from, const QString &unit)
{
    QDialog dialog(parent);
    dialog.setObjectName("opening");
    for (const auto &[key, name] : choices("kind"))
        if (key.toStdString() == kind)
            dialog.setWindowTitle(name);
    auto *form = new QFormLayout(&dialog);
    auto *width = new QLineEdit(from);
    width->setObjectName("openingWidth");
    form->addRow(tr("Width"), width);
    return run(dialog, form, width, unit) ? width->text().trimmed()
                                          : QString();
}

std::vector<std::pair<QString, QString>> choices(const std::string &key)
{
    if (key == "kind")
        return {{"opening", tr("Opening")},
                {"door", tr("Door")},
                {"window", tr("Window")}};
    if (key == "from" || key == "hinge")
        return {{"start", tr("Start of the wall")},
                {"end", tr("End of the wall")}};
    if (key == "swing")
        return {{"left", tr("Left of the wall")},
                {"right", tr("Right of the wall")}};
    return {};
}

// @impl 0f87-6b23-d30e-854b
std::vector<QPolygonF> symbol(const std::string &kind, const QPolygonF &area,
                              const std::string &hinge,
                              const std::string &swing)
{
    if (area.size() != 4)
        return {};
    // Right and left faces, each at the opening's start and end.
    const QPointF r0 = area[0], r1 = area[1], l1 = area[2], l0 = area[3];
    if (kind == "window")
        return {QPolygonF({r0, r1}), QPolygonF({l0, l1}),
                QPolygonF({(r0 + l0) / 2, (r1 + l1) / 2})};
    if (kind != "door")
        return {};
    const bool left = swing != "right", start = hinge != "end";
    const QPointF a = left ? l0 : r0, b = left ? l1 : r1;
    const QPointF at = start ? a : b, shut = (start ? b : a) - at;
    // Open, at a right angle to the wall, on the side it swings to.
    const QPointF along = b - a;
    const QPointF open = left ? QPointF(-along.y(), along.x())
                              : QPointF(along.y(), -along.x());
    QPolygonF arc;
    constexpr int kSteps = 32;
    for (int i = 0; i <= kSteps; ++i) {
        const double t = i * std::numbers::pi / 2 / kSteps;
        arc << at + open * std::cos(t) + shut * std::sin(t);
    }
    return {QPolygonF({at, at + open}), arc};
}

std::vector<QPolygonF> symbol(const Shape &s)
{
    if (!s.isOpening() || s.areas.empty())
        return {};
    return symbol(s.prop("kind"), s.areas[0], s.prop("hinge"),
                  s.prop("swing"));
}

} // namespace walls

// @impl 0f87-6b22-88ef-7110
void Viewer::makeWalls(const std::vector<std::string> &ids)
{
    json p = {{"ids", ids},
              {"width", wall_.width.toStdString()},
              {"side", wall_.side.toStdString()}};
    core_.run("geometry.wall", p);
}

// @impl 0f87-6b22-88ef-7110
void Viewer::drawWalls(QPainter &p, const std::vector<const Shape *> &shown)
{
    // Each stretch of wall between openings, with its wall.
    std::vector<const Shape *> walls;
    std::vector<QPolygonF> polygons;
    for (const Shape *s : shown)
        if (s->isWall())
            for (const QPolygonF &a : s->areas) {
                walls.push_back(s);
                polygons.push_back(a);
            }
    if (walls.empty())
        return;
    auto onScreen = [this](const QPolygonF &world) {
        QPolygonF q;
        for (QPointF w : world)
            q << toScreen(w);
        return q;
    };
    auto marked = [this](const Shape &s) {
        return !page_ && (core_.selected(s.id) || s.id == hoverId_ ||
                          std::find(opIds_.begin(), opIds_.end(), s.id) !=
                              opIds_.end());
    };
    auto colorOf = [this](const Shape &s) {
        return s.id == hoverId_ || !core_.selected(s.id)
                   ? palette::hover
                   : palette::selected;
    };
    // One area, so that no seam shows where two walls meet.
    QPainterPath area;
    area.setFillRule(Qt::WindingFill);
    for (const QPolygonF &w : polygons) {
        area.addPolygon(onScreen(w));
        area.closeSubpath();
    }
    p.setPen(Qt::NoPen);
    p.fillPath(area, defaultStyle(Entity::Wall).fill);
    for (std::size_t i = 0; i < walls.size(); ++i)
        if (marked(*walls[i])) {
            QColor tint = colorOf(*walls[i]);
            tint.setAlpha(60);
            QPainterPath one;
            one.addPolygon(onScreen(polygons[i]));
            p.fillPath(one, tint);
        }
    // The marked ones last: over their neighbors. Those that look the
    // same are one path, so that nothing shows where two are in line.
    const std::vector<std::vector<QLineF>> sides = walls::joined(polygons);
    for (bool on : {false, true}) {
        std::vector<std::pair<EntityStyle, QPainterPath>> paths;
        for (std::size_t i = 0; i < walls.size(); ++i) {
            if (marked(*walls[i]) != on)
                continue;
            EntityStyle look = lookOf(*walls[i]);
            if (on) {
                look.color = colorOf(*walls[i]);
                look.width = std::max(2.0, look.width + 1);
            }
            auto it = std::find_if(
                paths.begin(), paths.end(),
                [&look](const auto &known) { return known.first == look; });
            if (it == paths.end())
                it = paths.insert(paths.end(), {look, QPainterPath()});
            for (const QLineF &l : sides[i]) {
                it->second.moveTo(toScreen(l.p1()));
                it->second.lineTo(toScreen(l.p2()));
            }
        }
        for (const auto &[look, path] : paths)
            p.strokePath(path, QPen(look.color, look.width,
                                    graphics::penStyle(look.line)));
    }
}

// @impl 0f87-6b23-d30e-854b
void Viewer::drawOpenings(QPainter &p,
                          const std::vector<const Shape *> &shown)
{
    auto draw = [&](const std::vector<QPolygonF> &lines) {
        for (const QPolygonF &world : lines) {
            QPolygonF q;
            for (QPointF w : world)
                q << toScreen(w);
            p.drawPolyline(q);
        }
    };
    p.setBrush(Qt::NoBrush);
    for (const Shape *s : shown) {
        if (!s->isOpening() || s->areas.empty())
            continue;
        const bool selected = !page_ && core_.selected(s->id);
        const bool marked =
            !page_ && (selected || s->id == hoverId_ ||
                       std::find(opIds_.begin(), opIds_.end(), s->id) !=
                           opIds_.end());
        const bool wrong = !page_ && !s->problem.isEmpty();
        EntityStyle look = lookOf(*s);
        if (wrong)
            look.color = palette::over;
        if (marked) {
            look.color = selected && s->id != hoverId_ ? palette::selected
                                                       : palette::hover;
            look.width = std::max(2.0, look.width + 1);
        }
        if (marked || wrong) {
            // Its whole place: a plain one has nothing else to show.
            QPolygonF q;
            for (QPointF w : s->areas[0])
                q << toScreen(w);
            QColor tint = look.color;
            tint.setAlpha(60);
            QPainterPath area;
            area.addPolygon(q);
            p.fillPath(area, tint);
            p.setPen(QPen(look.color, 1, Qt::DashLine));
            p.drawPolygon(q);
        }
        p.setPen(QPen(look.color, look.width,
                      graphics::penStyle(look.line)));
        draw(walls::symbol(*s));
    }
}

// @impl 0f87-6b23-d30e-854b
std::string Viewer::openingKind() const
{
    switch (tool_) {
    case Tool::Opening:
        return "opening";
    case Tool::Door:
        return "door";
    case Tool::Window:
        return "window";
    default:
        return {};
    }
}

json Viewer::openingAsked(QPointF screen, bool flip)
{
    look(screen);
    const QPointF at = toWorld(screen);
    for (const std::string &id : under_.features) {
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

void Viewer::drawOpeningPreview(QPainter &p)
{
    if (openingKind().empty() || gesture_ == Gesture::Pan)
        return;
    const json asked = openingAsked(mouse_, shift_);
    if (asked.is_null())
        return;
    const auto would = core_.openingAt(asked);
    if (!would)
        return;
    QPolygonF area, q;
    for (const json &c : would->at("area")) {
        area << QPointF(c[0].get<double>(), c[1].get<double>());
        q << toScreen(area.back());
    }
    const QColor color =
        would->contains("problem") ? palette::over : palette::hover;
    QColor tint = color;
    tint.setAlpha(60);
    p.setPen(QPen(color, 1.5));
    p.setBrush(tint);
    p.drawPolygon(q);
    p.setBrush(Qt::NoBrush);
    for (const QPolygonF &world :
         walls::symbol(openingKind(), area, asked["hinge"], asked["swing"])) {
        QPolygonF line;
        for (QPointF w : world)
            line << toScreen(w);
        p.drawPolyline(line);
    }
}
