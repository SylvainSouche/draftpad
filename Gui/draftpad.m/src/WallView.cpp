// How the viewer draws walls, as one outline, and what is in them.
#include "Viewer.h"

#include "Graphics.h"
#include "Palette.h"
#include "Walls.h"

#include <QPainter>
#include <QPainterPath>

#include <algorithm>

// @impl 0f87-6b22-88ef-7110
void Viewer::drawWalls(QPainter &p, const Shapes &shown)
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
            q << port().toScreen(w);
        return q;
    };
    auto marked = [this](const Shape &s) {
        return !page_ && (core_.selected(s.id) || taken(s));
    };
    auto colorOf = [this](const Shape &s) {
        return s.id == now().hoverId || !core_.selected(s.id)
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
                it->second.moveTo(port().toScreen(l.p1()));
                it->second.lineTo(port().toScreen(l.p2()));
            }
        }
        for (const auto &[look, path] : paths)
            p.strokePath(path, QPen(look.color, look.width,
                                    graphics::penStyle(look.line)));
    }
}

// @impl 0f87-6b23-d30e-854b
void Viewer::drawOpenings(QPainter &p, const Shapes &shown)
{
    auto draw = [&](const std::vector<QPolygonF> &lines) {
        for (const QPolygonF &world : lines) {
            QPolygonF q;
            for (QPointF w : world)
                q << port().toScreen(w);
            p.drawPolyline(q);
        }
    };
    p.setBrush(Qt::NoBrush);
    for (const Shape *s : shown) {
        if (!s->isOpening() || s->areas.empty())
            continue;
        const bool selected = !page_ && core_.selected(s->id);
        const bool marked = !page_ && (selected || taken(*s));
        const bool wrong = !page_ && !s->problem.isEmpty();
        EntityStyle look = lookOf(*s);
        if (wrong)
            look.color = palette::over;
        if (marked) {
            look.color = selected && s->id != now().hoverId
                             ? palette::selected
                             : palette::hover;
            look.width = std::max(2.0, look.width + 1);
        }
        if (marked || wrong) {
            // Its whole place: a plain one has nothing else to show.
            QPolygonF q;
            for (QPointF w : s->areas[0])
                q << port().toScreen(w);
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
