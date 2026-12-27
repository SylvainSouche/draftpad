// The drawing on a page, to print or to export: in the print styles,
// without what only helps on the screen.
#include "Viewer.h"

#include "Graphics.h"

#include <QPainter>

#include <algorithm>
#include <set>

double Viewer::pointsPerUnit() const { return 72 / 25.4 * core_.mmPerUnit(); }

std::optional<QRectF> Viewer::drawingExtent(bool constraints) const
{
    const std::vector<const Shape *> order = core_.drawingOrder();
    std::vector<const Shape *> geometry;
    for (const Shape *s : order)
        if (s->role == "geometry" && s->kind != Shape::Kind::Guide &&
            !s->axis)
            geometry.push_back(s);
    std::optional<QRectF> box = shapesExtent(geometry);
    // A dimension's leader may be away from what it measures: the page
    // takes it in too.
    for (const Shape *s : order) {
        if (s->role != "annotation" &&
            !(constraints && s->role == "constraint"))
            continue;
        const auto leader = s->placeProp("leader");
        if (!leader)
            continue;
        // (united() would drop a box of no size: done by hand.)
        const double x = leader->x(), y = leader->y();
        if (!box)
            box = QRectF(x, y, 0, 0);
        else
            box = QRectF(QPointF(std::min(box->left(), x),
                                 std::min(box->top(), y)),
                         QPointF(std::max(box->right(), x),
                                 std::max(box->bottom(), y)));
    }
    return box;
}

void Viewer::paintPage(QPainter &p, QSizeF size, std::optional<double> ratio,
                       bool constraints)
{
    const Shapes order = core_.drawingOrder();
    const std::optional<QRectF> box = drawingExtent(constraints);
    ViewPort page;
    page.setSize(size);
    page.setPaperScale(pointsPerUnit());
    page.setRatio(1);
    if (box)
        page.fit(*box, 0.92);
    if (ratio)
        page.setRatio(*ratio);
    page_ = &page;
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setClipRect(QRectF(QPointF(), size));
    // @impl 0f87-6b22-88ef-7110
    // Walls without their lines, nor the points only those are on.
    drawWalls(p, order);
    drawOpenings(p, order);
    std::set<std::string> ofAxes, ofOthers;
    for (const Shape *s : order)
        if (s->role == "geometry")
            for (const nlohmann::json &r :
                 s->data.value("refs", nlohmann::json::array()))
                if (r.is_string())
                    (s->axis ? ofAxes : ofOthers).insert(r);
    auto printed = [&](const Shape &s) {
        const bool ofWall =
            s.axis || s.face ||
            (s.anonymous && ofAxes.count(s.id) && !ofOthers.count(s.id));
        return s.role == "geometry" && s.kind != Shape::Kind::Guide &&
               !ofWall;
    };
    // Points over the rest.
    for (const bool points : {false, true})
        for (const Shape *s : order)
            if (printed(*s) && (s->kind == Shape::Kind::Point) == points)
                drawShape(p, *s, lookOf(*s));
    for (const Shape *s : order)
        if (s->role == "annotation" ||
            (constraints && s->role == "constraint"))
            drawNote(p, *s);
    p.restore();
    page_ = nullptr;
}
