// The view: a widget that draws the drawing, and gives the mouse and the
// keys to the tool controller.
#include "Viewer.h"

#include "GpuSurface.h"
#include "Graphics.h"
#include "Palette.h"
#include "Plane.h"
#include "Settings.h"
#include "Symbols.h"

#include <QContextMenuEvent>
#include <QElapsedTimer>
#include <QKeyEvent>
#include <QLineF>
#include <QMouseEvent>
#include <QPainter>

#include <algorithm>
#include <cmath>
#include <cstdio>

using plane::distance;

Viewer::Viewer(Core &core, ViewPort &port, ToolController &tools,
               QWidget *parent)
    : QWidget(parent), core_(core), port_(port), tools_(tools)
{
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setMinimumSize(300, 200);
    port_.setSize(size());
    updatePaperScale();
    tools_.noteAt = [this](QPointF at) { return noteAt(at); };
    connect(&core_, &Core::changed, this, &Viewer::updatePaperScale);
    connect(&tools_, &ToolController::changed, this,
            qOverload<>(&Viewer::update));
    connect(&tools_, &ToolController::cursorChanged, this,
            [this](Qt::CursorShape shape) { setCursor(shape); });
}

void Viewer::updatePaperScale()
{
    port_.setPaperScale(logicalDpiX() / 25.4 * core_.mmPerUnit());
}

std::string Viewer::noteAt(QPointF screen) const
{
    // The last drawn is over the others.
    for (auto it = noteHits_.rbegin(); it != noteHits_.rend(); ++it)
        if (it->first.adjusted(-3, -3, 3, 3).contains(screen))
            return it->second;
    return std::string();
}

// --- events ----------------------------------------------------------

void Viewer::resizeEvent(QResizeEvent *e)
{
    port_.setSize(size());
    if (gpu_)
        gpu_->setGeometry(rect());
    QWidget::resizeEvent(e);
}

void Viewer::mousePressEvent(QMouseEvent *e)
{
    setFocus();
    tools_.mousePress(*e);
}

void Viewer::mouseMoveEvent(QMouseEvent *e) { tools_.mouseMove(*e); }

void Viewer::mouseReleaseEvent(QMouseEvent *e) { tools_.mouseRelease(*e); }

void Viewer::mouseDoubleClickEvent(QMouseEvent *e)
{
    if (!tools_.mouseDoubleClick(*e))
        QWidget::mouseDoubleClickEvent(e);
}

void Viewer::wheelEvent(QWheelEvent *e) { tools_.wheel(*e); }

void Viewer::keyPressEvent(QKeyEvent *e)
{
    if (!tools_.keyPress(*e))
        QWidget::keyPressEvent(e);
}

void Viewer::keyReleaseEvent(QKeyEvent *e)
{
    if (!tools_.keyRelease(*e))
        QWidget::keyReleaseEvent(e);
}

void Viewer::contextMenuEvent(QContextMenuEvent *e)
{
    if (tools_.contextClick())
        return;
    if (const std::string id = tools_.featureAt(e->pos()); !id.empty())
        emit contextMenuAsked(id, e->globalPos());
}

// --- repaints --------------------------------------------------------

// @impl 0f87-6b1a-933d-d70d
Viewer::Renderer Viewer::setRenderer(Renderer r)
{
    const bool gpu = r == Renderer::Gpu && GpuSurface::available();
    if (gpu && !gpu_) {
        gpu_ = new GpuSurface(*this);
        gpu_->setGeometry(rect());
        gpu_->show();
    } else if (!gpu && gpu_) {
        delete gpu_;
        gpu_ = nullptr;
    }
    gridKey_.clear(); // drawn again, for the surface in use
    update();
    return renderer();
}

void Viewer::update()
{
    QWidget::update();
    if (gpu_)
        gpu_->update();
}

void Viewer::paintEvent(QPaintEvent *)
{
    if (gpu_)
        return; // the GPU surface over it draws
    QPainter p(this);
    paintView(p);
}

void Viewer::paintView(QPainter &p)
{
    // With DRAFTPAD_PROFILE set, the time each frame takes.
    static const bool profile = qEnvironmentVariableIsSet("DRAFTPAD_PROFILE");
    QElapsedTimer frame;
    if (profile)
        frame.start();
    p.setRenderHint(QPainter::Antialiasing);
    drawGrid(p); // the background too
    drawHiddenWorld(p);
    drawOrigin(p);
    drawOtherTabs(p);
    const Shapes order = core_.drawingOrder();
    drawActiveTab(p, order);
    // @impl 0f87-6b19-b5f8-d7f9
    // Constraints and annotations over the geometry.
    noteHits_.clear();
    for (const Shape *s : order)
        if (s->role == "constraint" || s->role == "annotation")
            drawNote(p, *s);
    drawPluginPreview(p);
    drawToolPreview(p);
    drawOpeningPreview(p);
    drawSnap(p);
    // Fixed on the screen, over everything.
    drawGuidePreview(p);
    drawGuideValue(p);
    drawBox(p);
    drawAxisOverlay(p);
    drawRulers(p);
    if (profile)
        std::fprintf(stderr, "draftpad: %s frame %.2f ms\n",
                     gpu_ ? "gpu" : "cpu", frame.nsecsElapsed() / 1e6);
}

// --- the background --------------------------------------------------

// @impl 0f87-6b19-a995-19de
// @impl 0f87-6b1a-853e-6107
void Viewer::drawGrid(QPainter &p)
{
    // The background and the grid change only with the view, the size
    // and the settings: kept in a pixmap, a repaint for a mouse move
    // copies it.
    const ViewSettings &settings = ViewSettings::current();
    const qreal dpr = devicePixelRatioF();
    QString key = QString("%1 %2 %3 %4 %5 %6 %7 %8")
                      .arg(width())
                      .arg(height())
                      .arg(dpr)
                      .arg(port().state().center.x(), 0, 'g', 17)
                      .arg(port().state().center.y(), 0, 'g', 17)
                      .arg(port().scale(), 0, 'g', 17)
                      .arg(settings.background.name(QColor::HexArgb))
                      .arg(settings.grid ? settings.gridSpacing : 0);
    if (key != gridKey_ || gridCache_.isNull()) {
        gridKey_ = key;
        if (gridCache_.size() != size() * dpr) { // kept while it fits
            gridCache_ = QPixmap(size() * dpr);
            gridCache_.setDevicePixelRatio(dpr);
        }
        gridCache_.fill(settings.background);
        if (settings.grid) {
            QPainter g(&gridCache_);
            paintGrid(g);
        }
    }
    p.drawPixmap(0, 0, gridCache_);
}

void Viewer::paintGrid(QPainter &p)
{
    // Every decade step that is at least the set spacing apart is
    // drawn, the denser ones fainter: the grid adapts to the zoom.
    // Each line once, at its coarsest level, as a rectangle one device
    // pixel wide: a plain fill, much faster than a translucent line.
    const double least = ViewSettings::current().gridSpacing;
    p.setRenderHint(QPainter::Antialiasing, false);
    QPointF w0 = port().toWorld({0, double(height())});
    QPointF w1 = port().toWorld({double(width()), 0});
    int k = int(std::floor(std::log10(least / port().scale())));
    // A line of a level used to be drawn by every finer level too: its
    // opacity is what those draws gave, so the grid looks the same.
    auto drawn = [&](int level) {
        const double step = std::pow(10.0, level);
        return step * port().scale() >= least &&
               (w1.x() - w0.x()) / step <= 2000;
    };
    auto opacity = [&](int level) {
        double px = std::pow(10.0, level) * port().scale();
        return (std::clamp((px - least) / 60.0, 0.0, 1.0) * 34 + 8) / 255;
    };
    const qreal dpr = p.device()->devicePixelRatioF();
    const double thin = 1 / dpr;
    auto snap = [dpr](double v) { return std::floor(v * dpr) / dpr; };
    QList<QRectF> lines;
    for (int level = k + 3; level >= k; --level) {
        const double step = std::pow(10.0, level);
        if (!drawn(level))
            continue;
        const bool coarser = level < k + 3; // a coarser level is drawn
        auto onCoarser = [&](double i) {
            return coarser && std::fmod(std::abs(i), 10.0) < 0.5;
        };
        lines.clear();
        for (double i = std::ceil(w0.x() / step); i * step <= w1.x(); ++i)
            if (!onCoarser(i)) {
                double sx = snap(port().toScreen({i * step, 0}).x());
                lines.append(QRectF(sx, 0, thin, height()));
            }
        for (double i = std::ceil(w0.y() / step); i * step <= w1.y(); ++i)
            if (!onCoarser(i)) {
                double sy = snap(port().toScreen({0, i * step}).y());
                lines.append(QRectF(0, sy, width(), thin));
            }
        double clear = 1;
        for (int finer = level; finer >= k; --finer)
            if (drawn(finer))
                clear *= 1 - opacity(finer);
        const QColor ink(0, 0, 0, int(std::lround((1 - clear) * 255)));
        for (const QRectF &r : lines)
            p.fillRect(r, ink);
    }
}

// @impl 0f87-6b1a-a49c-c727
void Viewer::drawHiddenWorld(QPainter &p)
{
    // The hidden world, tinted, so that it is not taken for the other.
    if (!core_.showing().hidden)
        return;
    p.fillRect(rect(), palette::hiddenWorld);
    QColor ink = palette::hiddenWorld;
    ink.setAlpha(255);
    p.setPen(ink.darker(160));
    p.drawText(rect().adjusted(0, 0, -10, -8),
               Qt::AlignRight | Qt::AlignBottom, tr("Hidden elements"));
}

// @impl 0f87-6b19-a995-19de
void Viewer::drawOrigin(QPainter &p)
{
    // The origin reference, red; its point and axes are selectable.
    const QPointF o = port().toScreen({0, 0});
    const double arm = marks::kOriginArm;
    auto framePen = [&](const char *id) {
        const QColor c = frameColor(id);
        p.setPen(QPen(c, c == ViewSettings::current().frame ? 1.5 : 2.5));
    };
    framePen("frame:x-axis");
    p.drawLine(o, o + QPointF(arm, 0));
    p.drawLine(o + QPointF(arm, 0), o + QPointF(arm - 6, -3));
    p.drawLine(o + QPointF(arm, 0), o + QPointF(arm - 6, 3));
    p.drawText(o + QPointF(arm + 2, 4), "x");
    framePen("frame:y-axis");
    p.drawLine(o, o - QPointF(0, arm));
    p.drawLine(o - QPointF(0, arm), o - QPointF(3, arm - 6));
    p.drawLine(o - QPointF(0, arm), o - QPointF(-3, arm - 6));
    p.drawText(o + QPointF(-3, -arm - 3), "y");
    framePen("frame:origin");
    p.drawEllipse(o, 2.5, 2.5);
}

QColor Viewer::frameColor(const std::string &id) const
{
    bool hot = now().hoverId == id;
    for (const ToolPick &k : now().picked)
        hot = hot || k.id == id;
    if (hot)
        return palette::hover;
    if (core_.selected(id))
        return palette::selected;
    return ViewSettings::current().frame;
}

// --- styles ----------------------------------------------------------

// @impl 0f87-6b22-5a9a-6a83
EntityStyle Viewer::defaultStyle(Entity e) const
{
    EntityStyle s =
        Styles::current().of(page_ ? Medium::Print : Medium::Screen, e);
    if (page_) { // millimeters, on a page in points
        s.width *= 72 / 25.4;
        s.size *= 72 / 25.4;
        s.text *= 72 / 25.4;
    }
    return s;
}

// @impl 0f87-6b22-5a9a-6a83
EntityStyle Viewer::lookOf(const Shape &s) const
{
    EntityStyle look = defaultStyle(entityOf(s));
    if (s.kind == Shape::Kind::Point) {
        // A construction point keeps a point's symbol and text.
        const EntityStyle point = defaultStyle(Entity::Point);
        look.point = point.point;
        look.size = point.size;
        look.font = point.font;
        look.text = point.text;
    }
    // @impl 0f87-6b1c-26e7-7408
    const Shape::Graphics &g = s.graphics;
    if (g.color.isValid())
        look.color = g.color;
    if (!g.line.isEmpty())
        look.line = g.line;
    if (g.width > 0)
        look.width = g.width;
    if (!g.point.isEmpty())
        look.point = g.point;
    if (g.size > 0)
        look.size = g.size;
    return look;
}

// @impl 0f87-6b22-5a9a-6a83
EntityStyle Viewer::noteLook(const Shape &s) const
{
    const bool annotation = s.role == "annotation";
    EntityStyle look =
        defaultStyle(annotation ? Entity::Annotation : Entity::Constraint);
    if (page_)
        return look;
    if (core_.selected(s.id) || s.id == now().hoverId) {
        look.color = core_.selected(s.id) ? palette::selected
                                          : palette::hover;
        look.width = std::max(2.0, look.width + 0.8);
    } else if (!annotation) {
        // @impl 0f87-6b19-b5f8-d7f9
        if (core_.overConstrained(s.id))
            look.color = defaultStyle(Entity::ConstraintOver).color;
        // @impl 0f87-6b19-e83a-7df9
        // Orange once the constraints linked with it leave no degree of
        // freedom.
        else if (core_.groupFull(s.id))
            look.color = defaultStyle(Entity::ConstraintFull).color;
    }
    return look;
}

// --- features --------------------------------------------------------

// @impl 0f87-6b19-fa5e-d130
void Viewer::drawOtherTabs(QPainter &p)
{
    // Faint, as construction lines without names: there to snap and
    // constrain to. Hidden layers do not show, in any tab.
    if (!core_.showing().otherTabs)
        return;
    const EntityStyle faint{palette::otherTab, "dash", 1, "cross", 8};
    for (const Shape &s : core_.shapes())
        if (s.active && !core_.onActiveTab(s) && core_.shown(s) &&
            s.role == "geometry")
            drawShape(p, s, faint, false, false);
}

// @impl 0f87-6b19-b088-ecd0
bool Viewer::taken(const Shape &s) const
{
    // What a click would take, and what a tool took.
    const ToolState &t = now();
    if (s.id == t.hoverId || s.id == t.target || s.id == t.cutter)
        return true;
    for (const ToolPick &k : t.picked)
        if (k.id == s.id)
            return true;
    return std::find(t.opIds.begin(), t.opIds.end(), s.id) != t.opIds.end();
}

void Viewer::drawActiveTab(QPainter &p, const Shapes &order)
{
    // Guides under the rest, points over it.
    auto passOf = [](const Shape &s) {
        return s.kind == Shape::Kind::Guide   ? 0
               : s.kind == Shape::Kind::Point ? 2
                                              : 1;
    };
    for (int pass = 0; pass < 3; ++pass) {
        if (pass == 1) {
            drawWalls(p, order);
            drawOpenings(p, order);
        }
        for (const Shape *s : order) {
            if (passOf(*s) != pass)
                continue;
            // @impl 0f87-6b1c-26e7-7408
            // Its own color and width; selected (purple) or taken (blue),
            // a little wider.
            const bool chosen = core_.selected(s->id), pre = taken(*s);
            // @impl 0f87-6b22-88ef-7110
            // A wall's face is part of the outline, unless it is what
            // a click would take.
            if (s->face && !chosen && !pre)
                continue;
            EntityStyle look = lookOf(*s);
            if (chosen || pre) {
                look.color = pre ? palette::hover : palette::selected;
                look.width = std::max(2.0, look.width + 1);
            }
            drawShape(p, *s, look, chosen || pre);
        }
    }
}

void Viewer::drawShape(QPainter &p, const Shape &s, const EntityStyle &look,
                       bool chosen, bool label)
{
    p.setPen(QPen(look.color, look.width, graphics::penStyle(look.line)));
    p.setBrush(Qt::NoBrush);
    switch (s.kind) {
    case Shape::Kind::Point:
        drawPointShape(p, s, look, chosen, label);
        break;
    case Shape::Kind::Line:
        drawLineShape(p, s);
        break;
    case Shape::Kind::Circle: {
        const double r = s.radius * port().scale();
        p.drawEllipse(port().toScreen(s.a), r, r);
        break;
    }
    case Shape::Kind::Arc:
        drawWorldArc(p, s.a, s.radius, s.start, s.sweep);
        break;
    case Shape::Kind::Guide:
        if (s.vertical) {
            const double x = port().toScreen({s.position, 0}).x();
            p.drawLine(QPointF(x, 0), QPointF(x, height()));
        } else {
            const double y = port().toScreen({0, s.position}).y();
            p.drawLine(QPointF(0, y), QPointF(width(), y));
        }
        break;
    case Shape::Kind::Other:
        break;
    }
}

void Viewer::drawLineShape(QPainter &p, const Shape &s)
{
    QPointF a = port().toScreen(s.a), b = port().toScreen(s.b);
    if (s.infinite) {
        const double n = plane::length(b - a);
        if (n < 1e-9)
            return;
        // Past the surface, wherever its point is.
        const QSizeF size = port().size();
        const QPointF middle(size.width() / 2, size.height() / 2);
        const double far =
            4 * (size.width() + size.height()) + distance(a, middle);
        const QPointF d = (b - a) / n;
        b = a + d * far;
        a -= d * far;
    }
    p.drawLine(a, b);
}

void Viewer::drawPointShape(QPainter &p, const Shape &s,
                            const EntityStyle &look, bool chosen, bool label)
{
    const QPointF c = port().toScreen(s.a);
    const Shape::Graphics &g = s.graphics;
    const double bigger = chosen ? 2 : 0;
    drawMarkerNote(p, s, look.color);
    p.setPen(QPen(look.color, look.width, graphics::penStyle(look.line)));
    p.setBrush(Qt::NoBrush);
    double size = look.size + bigger;
    if (const SymbolArt *marker =
            g.point == "svg" ? symbolArt(core_, g.marker) : nullptr) {
        size = bigger + (g.size > 0 ? g.size
                                    : 3 * defaultStyle(Entity::Point).size);
        drawSymbol(p, *marker, c, size, look.color,
                   g.width > 0 ? std::max(1.0, g.width / 2) : 1);
        p.setPen(QPen(look.color, look.width));
    } else if (s.anonymous && g.point.isEmpty() && g.size <= 0) {
        p.setPen(Qt::NoPen);
        p.setBrush(look.color);
        p.drawEllipse(c, look.width + 0.5, look.width + 0.5);
    } else {
        // Its symbol, its size: what is unset, the default's.
        graphics::drawPoint(p, c, look.point, size, look.color, look.width);
    }
    if (!label || s.anonymous)
        return;
    const QFont was = p.font();
    p.setFont(graphics::textFont(look, was));
    p.drawText(c + QPointF(size / 2 + 2, -size / 2 - 2), s.name);
    p.setFont(was);
}

// @impl 0f87-6b1c-3f2d-be22
void Viewer::drawMarkerNote(QPainter &p, const Shape &s, const QColor &color)
{
    // At an offset and of a size in pixels, or in drawing units.
    const Shape::Graphics::Annotation &a = s.graphics.annotation;
    const SymbolArt *art = symbolArt(core_, a.symbol);
    if (!art)
        return;
    const QPointF c = port().toScreen(s.a);
    const QPointF at = a.drawingUnit
                           ? port().toScreen(s.a + a.offset)
                           : c + QPointF(a.offset.x(), -a.offset.y());
    const double size = a.drawingUnit ? a.size * port().scale() : a.size;
    drawSymbol(p, *art, at, size, color, 1);
    if (!a.leader)
        return;
    // From the point to where it meets what the symbol draws (its ink's
    // box); to the symbol's center if it does not.
    const double k = size / std::max(art->box.width(), art->box.height());
    const QRectF ink(at + (art->ink.topLeft() - art->box.center()) * k,
                     art->ink.size() * k);
    const QPointF end = graphics::entry(c, at, ink).value_or(at);
    if (QLineF(c, end).length() > 2) {
        p.setPen(QPen(color, 1));
        p.drawLine(c, end);
    }
}

void Viewer::drawWorldArc(QPainter &p, QPointF center, double r,
                          double start, double sweep)
{
    graphics::drawArc(p, port().toScreen(center), r * port().scale(), start,
                      sweep);
}

void Viewer::drawNote(QPainter &p, const Shape &s, const Shapes *inputs)
{
    QColor behind =
        page_ ? QColor(Qt::white) : ViewSettings::current().background;
    behind.setAlpha(200);
    NotePainter note(p, core_, port(), noteLook(s), behind);
    note.draw(s, inputs);
    if (!page_ && !inputs)
        noteHits_.insert(noteHits_.end(), note.hits().begin(),
                         note.hits().end());
}
