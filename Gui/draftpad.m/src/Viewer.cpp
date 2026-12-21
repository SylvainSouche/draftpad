#include "Viewer.h"
#include "GpuSurface.h"
#include "Symbols.h"

#include "Palette.h"
#include "Plane.h"
#include "Settings.h"

#include <dp/Units.h>

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QWheelEvent>

#include <algorithm>
#include <numbers>
#include <cmath>
#include <cstdio>

using json = nlohmann::json;

using plane::distance;

namespace {


} // namespace

Viewer::Viewer(Core &core, QWidget *parent) : QWidget(parent), core_(core)
{
    under_ = core_.under({0, 0}, 0);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setMinimumSize(300, 200);
    connect(&core_, &Core::changed, this, [this] {
        look(mouse_);
        update();
    });
    connect(&core_, &Core::selectionChanged, this,
            qOverload<>(&Viewer::update));
}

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

void Viewer::resizeEvent(QResizeEvent *e)
{
    if (gpu_)
        gpu_->setGeometry(rect());
    QWidget::resizeEvent(e);
}

QPointF Viewer::toWorld(QPointF s) const
{
    QSizeF a = area();
    return {view_.center.x() + (s.x() - a.width() / 2.0) / view_.scale,
            view_.center.y() - (s.y() - a.height() / 2.0) / view_.scale};
}

QPointF Viewer::toScreen(QPointF w) const
{
    QSizeF a = area();
    return {a.width() / 2.0 + (w.x() - view_.center.x()) * view_.scale,
            a.height() / 2.0 - (w.y() - view_.center.y()) * view_.scale};
}

// @impl 0f87-6b19-a995-19de
void Viewer::recordView()
{
    if (!undo_.empty() && undo_.back() == view_)
        return;
    undo_.push_back(view_);
    if (undo_.size() > 200)
        undo_.erase(undo_.begin());
    redo_.clear();
}

void Viewer::setView(const ViewState &v, bool record)
{
    if (v == view_)
        return;
    if (record)
        recordView();
    view_ = v;
    view_.scale = std::clamp(view_.scale, 1e-6, 1e7);
    look(mouse_);
    update();
    emit viewChanged();
}

void Viewer::undoView()
{
    if (undo_.empty())
        return;
    redo_.push_back(view_);
    view_ = undo_.back();
    undo_.pop_back();
    update();
    emit viewChanged();
}

void Viewer::redoView()
{
    if (redo_.empty())
        return;
    undo_.push_back(view_);
    view_ = redo_.back();
    redo_.pop_back();
    update();
    emit viewChanged();
}

// @impl 0f87-6b19-a995-19de
void Viewer::zoomAt(QPointF s, double factor, bool record)
{
    QPointF w = toWorld(s);
    ViewState v = view_;
    v.scale = std::clamp(view_.scale * factor, 1e-6, 1e7);
    // The drawing point under s stays under s.
    v.center = {w.x() - (s.x() - width() / 2.0) / v.scale,
                w.y() + (s.y() - height() / 2.0) / v.scale};
    setView(v, record);
}

std::optional<QRectF> shapesExtent(const std::vector<const Shape *> &shapes)
{
    double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300;
    auto add = [&](QPointF p) {
        x0 = std::min(x0, p.x());
        y0 = std::min(y0, p.y());
        x1 = std::max(x1, p.x());
        y1 = std::max(y1, p.y());
    };
    for (const Shape *s : shapes) {
        switch (s->kind) {
        case Shape::Kind::Point:
            add(s->a);
            break;
        case Shape::Kind::Line:
            add(s->a);
            add(s->b);
            break;
        case Shape::Kind::Circle:
        case Shape::Kind::Arc:
            add(s->a - QPointF(s->radius, s->radius));
            add(s->a + QPointF(s->radius, s->radius));
            break;
        default:
            // A wall, or an opening with its door.
            for (const QPolygonF &a : s->areas)
                for (QPointF p : a)
                    add(p);
            for (const QPolygonF &l : walls::symbol(*s))
                for (QPointF p : l)
                    add(p);
            break;
        }
    }
    if (x0 > x1)
        return std::nullopt;
    return QRectF(QPointF(x0, y0), QPointF(x1, y1));
}

bool Viewer::fit(const std::vector<const Shape *> &shapes)
{
    std::optional<QRectF> box = shapesExtent(shapes);
    if (!box)
        return false;
    ViewState v;
    double w = std::max(box->width(), 1e-3);
    double h = std::max(box->height(), 1e-3);
    v.center = box->center();
    v.scale = 0.85 * std::min(width() / w, height() / h);
    // A lone point is shown at the current zoom.
    if (box->width() < 1e-9 && box->height() < 1e-9)
        v.scale = view_.scale;
    setView(v);
    return true;
}

void Viewer::reframe()
{
    std::vector<const Shape *> all;
    for (const Shape &s : core_.shapes())
        if (s.active && core_.onActiveTab(s) && core_.shown(s))
            all.push_back(&s);
    if (!fit(all))
        setView(ViewState{});
}

void Viewer::zoomOnSelection()
{
    std::vector<const Shape *> chosen;
    for (const std::string &id : core_.selection())
        if (const Shape *s = core_.shape(id); s && s->active)
            chosen.push_back(s);
    fit(chosen);
}

double Viewer::paperScale() const
{
    // Pixels per drawing unit on paper, at 1:1.
    double mmPerUnit = 1;
    try {
        mmPerUnit = dp::unitInMm(core_.unit().toStdString());
    } catch (...) {
    }
    return logicalDpiX() / 25.4 * mmPerUnit;
}

double Viewer::scaleRatio() const { return view_.scale / paperScale(); }

// @impl 0f87-6b1a-4b77-d8f3
void Viewer::setScaleRatio(double ratio)
{
    ViewState v = view_;
    v.scale = ratio * paperScale();
    setView(v);
}

QString Viewer::scaleText() const
{
    // Pixels per drawing unit, against pixels per paper unit.
    double r = scaleRatio();
    auto fmt = [](double x) {
        return QString::number(x, 'g', x >= 100 ? 4 : 3);
    };
    return r >= 1 ? fmt(r) + ":1" : "1:" + fmt(1 / r);
}

void Viewer::setTool(Tool tool, bool persistent)
{
    tool_ = tool;
    persistent_ = tool != Tool::Select && persistent;
    inputs_.clear();
    preview_.reset();
    picked_.clear();
    placing_ = false;
    pickPreview_.reset();
    resetOperation();
    restoreCursor();
    if (tool != Tool::Select)
        consumeSelection();
    updatePrompt();
    update();
    emit toolChanged();
}

// @impl 0f87-6b19-b088-ecd0
void Viewer::consumeSelection()
{
    // The selected points are the command's first inputs, in the order
    // they were selected; the selection is then used up.
    std::vector<Input> points;
    for (const std::string &id : core_.selection())
        if (const Shape *s = core_.shape(id);
            s && s->kind == Shape::Kind::Point)
            points.push_back({s->a, Core::refOf(id), Candidate::Kind::Point});
    if (tool_ == Tool::Plugin) {
        // The selected features, as far as the tool's forms take them.
        std::vector<std::string> chosen = core_.selection();
        for (const std::string &id : chosen) {
            const Shape *s = core_.shape(id);
            if (!s || placing_)
                break;
            std::vector<std::string> next = nextKinds();
            std::vector<std::string> kinds = s->inputKinds();
            auto k = std::find_first_of(kinds.begin(), kinds.end(),
                                        next.begin(), next.end());
            if (k == kinds.end())
                break;
            picked_.push_back({*k, Core::refOf(id), s->a, id});
            if (exactForm()) {
                if (plugin_.value("leader", false) ||
                    plugin_.value("text", false))
                    placing_ = true;
                else
                    makePlugin(std::nullopt);
            }
        }
        if (!picked_.empty())
            core_.setSelection({});
        return;
    }
    // @impl 0f87-6b19-fc44-7cc4
    // Symmetry copies what is selected; split, cut and relimit take a
    // selected line, circle or arc.
    if (tool_ == Tool::Symmetry) {
        for (const std::string &id : core_.selectedFeatures())
            if (!Core::isFrame(id))
                opIds_.push_back(id);
        opIdsDone_ = !opIds_.empty();
        if (opIdsDone_)
            core_.setSelection({});
        return;
    }
    // @impl 0f87-6b22-88ef-7110
    // Wall takes every line selected, at once.
    if (tool_ == Tool::Wall) {
        if (const auto ids = selectedForWalls(); !ids.empty()) {
            makeWalls(ids);
            finish();
        }
        return;
    }
    if (tool_ == Tool::Split || tool_ == Tool::Cut ||
        tool_ == Tool::Relimit) {
        if (core_.selection().size() == 1)
            if (const Shape *s = core_.shape(core_.selection().front());
                s && core_.onActiveTab(*s) &&
                (s->kind == Shape::Kind::Line ||
                 s->kind == Shape::Kind::Circle ||
                 s->kind == Shape::Kind::Arc)) {
                target_ = s->id;
                core_.setSelection({});
            }
        return;
    }
    if (points.empty() || tool_ == Tool::Point ||
        tool_ == Tool::Polyline)
        return;
    core_.setSelection({});
    std::size_t want = tool_ == Tool::Line || tool_ == Tool::Arc ? 2 : 1;
    if (points.size() > want)
        points.resize(want);
    inputs_ = points;
    if (tool_ == Tool::Line && inputs_.size() == 2) {
        core_.run("feature.create",
                  {{"type", "line"},
                   {"refs", {inputs_[0].value, inputs_[1].value}}});
        finish();
    }
}

void Viewer::restoreCursor()
{
    setCursor(tool_ == Tool::Select ? Qt::ArrowCursor : Qt::CrossCursor);
}

void Viewer::updatePrompt()
{
    QString what;
    switch (tool_) {
    case Tool::Select:
        what = "";
        break;
    case Tool::Point:
        what = tr("Point: click where it goes");
        break;
    case Tool::Line:
        what = inputs_.empty() ? tr("Line: click its first point")
                               : tr("Line: click its second point");
        break;
    case Tool::Circle:
        what = inputs_.empty() ? tr("Circle: click its center")
                               : tr("Circle: click a point on it");
        break;
    case Tool::Arc:
        what = inputs_.empty()       ? tr("Arc: click its center")
               : inputs_.size() == 1 ? tr("Arc: click where it starts")
                                     : tr("Arc: click where it ends, "
                                          "counterclockwise");
        break;
    case Tool::Polyline:
        what = inputs_.empty()
                   ? tr("Polyline: click its first point; drag for an "
                        "arc")
                   : tr("Polyline: click the next point, drag for an "
                        "arc; double click the last one, or right click "
                        "or Enter to end; the first point closes");
        break;
    case Tool::Split:
        what = target_.empty() ? tr("Split: click a line, circle or arc")
                               : tr("Split: click where to cut it; a "
                                    "double click or Enter ends");
        break;
    case Tool::Cut:
        what = target_.empty() ? tr("Cut: click a line, circle or arc")
                               : tr("Cut: click what cuts it, a line, "
                                    "circle or point");
        break;
    case Tool::Relimit:
        what = target_.empty()   ? tr("Relimit: click a line, circle or "
                                      "arc")
               : cutter_.empty() ? tr("Relimit: click what cuts it")
                                 : tr("Relimit: click the part to keep");
        break;
    case Tool::Symmetry:
        what = !opIdsDone_ ? tr("Symmetry: click what to copy; a double "
                                "click or Enter goes on")
               : keepSymmetric_
                   ? tr("Symmetry: click the axis or center; the copy "
                        "stays symmetric")
                   : tr("Symmetry: click the axis or center");
        break;
    case Tool::Wall:
        what = tr("Wall: click a line");
        break;
    // @impl 0f87-6b23-d30e-854b
    case Tool::Opening:
        what = tr("Opening: click a wall");
        break;
    case Tool::Door:
        what = tr("Door: click a wall, on the side it opens to; shift "
                  "hinges it at its other side");
        break;
    case Tool::Window:
        what = tr("Window: click a wall");
        break;
    case Tool::Plugin: {
        what = QString::fromStdString(plugin_.value("label", "")) + ": ";
        if (placing_) {
            what += plugin_.value("text", false)
                        ? tr("click where the text goes")
                        : tr("click where it goes");
        } else {
            static const std::map<std::string, QString> names = {
                {"point", tr("a point")},   {"line", tr("a line")},
                {"circle", tr("a circle")}, {"curve", tr("a curve")},
                {"feature", tr("a feature")}};
            QStringList kinds;
            for (const std::string &k : nextKinds())
                kinds << names.at(k);
            if (plugin_.value("text", false) && picked_.empty())
                kinds << tr("where the text goes");
            what += tr("click ") + kinds.join(tr(" or "));
        }
        break;
    }
    }
    if (!what.isEmpty())
        what += persistent_ ? tr(" (Escape ends)") : "";
    emit prompt(what);
}

// @impl 0f87-6b19-b088-ecd0
void Viewer::look(QPointF screen)
{
    under_ = core_.under(toWorld(screen), kPick / view_.scale);
}

// @impl 0f87-6b19-b088-ecd0
Viewer::Input Viewer::inputAt(QPointF s, bool quantize)
{
    look(s);
    // By default, the candidate with the fewest degrees of freedom.
    const Candidate &c = under_.candidates.front();
    // The point a line or a polyline's next element starts from.
    std::optional<QPointF> start;
    if ((tool_ == Tool::Line || tool_ == Tool::Polyline) && !inputs_.empty())
        start = tool_ == Tool::Polyline && !poly_.empty() ? poly_.back().to.at
                                                          : inputs_[0].at;
    const bool along = quantize && start;
    // @impl 0f87-6b1f-f1df-5886
    // On a curve, the quantized direction is kept: the end goes where
    // it meets the curve; if it does not, the curve is let go.
    if (along && c.kind == Candidate::Kind::On) {
        const QPointF from = *start;
        if (auto r = core_.run("input.snap", {{"at", {c.at.x(), c.at.y()}},
                                              {"from", {from.x(), from.y()}},
                                              {"on", c.input["on"]}});
            r && r->value("on", false)) {
            QPointF w((*r)["at"][0].get<double>(),
                      (*r)["at"][1].get<double>());
            return {w,
                    {{"on", c.input["on"]}, {"at", {w.x(), w.y()}}},
                    c.kind,
                    c.anchors};
        }
    } else if (c.kind != Candidate::Kind::Free) {
        return {c.at, c.input, c.kind, c.anchors};
    }
    QPointF w = c.at;
    if (quantize) {
        // The core decides where a quantized input lands.
        json p = {{"at", {w.x(), w.y()}}};
        if (start)
            p["from"] = {start->x(), start->y()};
        if (auto r = core_.run("input.snap", p))
            w = {(*r)["at"][0].get<double>(), (*r)["at"][1].get<double>()};
    }
    return {w, json::array({w.x(), w.y()})};
}

void Viewer::select(QPointF screen, bool toggle)
{
    std::string id = featureAt(screen);
    std::vector<std::string> sel = toggle ? core_.selection()
                                          : std::vector<std::string>{};
    if (!id.empty()) {
        auto it = std::find(sel.begin(), sel.end(), id);
        if (it != sel.end())
            sel.erase(it);
        else
            sel.push_back(id);
    }
    core_.setSelection(sel);
}

// @impl 0f87-6b1a-4f8d-740f
void Viewer::selectBox(QPointF from, QPointF to, bool add)
{
    QRectF box = QRectF(from, to).normalized();
    bool window = to.x() >= from.x();
    // A shape as a polyline on the screen.
    auto outline = [this](const Shape &s) {
        std::vector<QPointF> pts;
        auto arc = [&](double from, double sweep) {
            int n = std::max(8, int(std::abs(sweep) / 5));
            for (int i = 0; i <= n; ++i) {
                double t = (from + sweep * i / n) * std::numbers::pi / 180;
                pts.push_back(toScreen(
                    s.a + s.radius * QPointF(std::cos(t), std::sin(t))));
            }
        };
        switch (s.kind) {
        case Shape::Kind::Point:
            pts = {toScreen(s.a)};
            break;
        case Shape::Kind::Line:
            if (!s.infinite)
                pts = {toScreen(s.a), toScreen(s.b)};
            break;
        case Shape::Kind::Circle:
            arc(0, 360);
            break;
        case Shape::Kind::Arc:
            arc(s.start, s.sweep);
            break;
        case Shape::Kind::Other:
            // A wall's, or an opening's; whole, whatever is in it.
            for (const QPolygonF &a : s.areas)
                for (qsizetype i = 0; i <= a.size() && !a.isEmpty(); ++i)
                    pts.push_back(toScreen(a[i % a.size()]));
            break;
        default: // guides, constraints and annotations: by click only
            break;
        }
        return pts;
    };
    auto touches = [&box](const std::vector<QPointF> &pts) {
        for (const QPointF &q : pts)
            if (box.contains(q))
                return true;
        const QLineF sides[] = {{box.topLeft(), box.topRight()},
                                {box.topRight(), box.bottomRight()},
                                {box.bottomRight(), box.bottomLeft()},
                                {box.bottomLeft(), box.topLeft()}};
        for (std::size_t i = 1; i < pts.size(); ++i)
            for (const QLineF &side : sides)
                if (QLineF(pts[i - 1], pts[i]).intersects(side, nullptr) ==
                    QLineF::BoundedIntersection)
                    return true;
        return false;
    };
    std::vector<std::string> sel = add ? core_.selection()
                                       : std::vector<std::string>{};
    for (const Shape &s : core_.shapes()) {
        if (!core_.shown(s) || !core_.onActiveTab(s) || s.face)
            continue;
        std::vector<QPointF> pts = outline(s);
        if (pts.empty())
            continue;
        bool in = window ? std::all_of(pts.begin(), pts.end(),
                                       [&box](const QPointF &q) {
                                           return box.contains(q);
                                       })
                         : touches(pts);
        if (in && std::find(sel.begin(), sel.end(), s.id) == sel.end())
            sel.push_back(s.id);
    }
    core_.setSelection(sel);
}

void Viewer::drawBox(QPainter &p)
{
    if (gesture_ != Gesture::Box)
        return;
    QRectF box = QRectF(pressAt_, mouse_).normalized();
    bool window = mouse_.x() >= pressAt_.x();
    QColor c = palette::accent;
    p.save();
    p.setPen(QPen(c, 1, window ? Qt::SolidLine : Qt::DashLine));
    c.setAlpha(window ? 40 : 24);
    p.setBrush(c);
    p.drawRect(box);
    p.restore();
}

void Viewer::click(QPointF s, Qt::KeyboardModifiers mods)
{
    if (picker) {
        Pick k{inputAt(s, mods & Qt::ShiftModifier).value, featureAt(s)};
        picker(k);
        return;
    }
    if (tool_ == Tool::Select) {
        select(s, mods & (Qt::ShiftModifier | Qt::ControlModifier));
        return;
    }
    if (tool_ == Tool::Plugin) {
        shift_ = mods & Qt::ShiftModifier;
        clickPlugin(s);
        return;
    }
    if (tool_ == Tool::Split || tool_ == Tool::Cut ||
        tool_ == Tool::Relimit || tool_ == Tool::Symmetry ||
        tool_ == Tool::Wall || !openingKind().empty()) {
        shift_ = mods & Qt::ShiftModifier;
        clickOperation(s);
        return;
    }
    Input in = inputAt(s, mods & Qt::ShiftModifier);
    std::optional<json> made;
    switch (tool_) {
    case Tool::Select:
    case Tool::Plugin:
    case Tool::Split:
    case Tool::Cut:
    case Tool::Relimit:
    case Tool::Symmetry:
    case Tool::Wall:
    case Tool::Opening:
    case Tool::Door:
    case Tool::Window:
        return;
    case Tool::Arc:
        clickArc(in);
        return;
    case Tool::Polyline:
        clickPolyline(in, false, {});
        return;
    case Tool::Point:
        // A named point where the candidate is, anchored as it says.
        if (in.kind == Candidate::Kind::Point) {
            emit prompt(tr("A point is already there"));
            return;
        }
        made = core_.run("feature.create",
                         {{"type", "point"},
                          {"params", {in.at.x(), in.at.y()}},
                          {"anchors", in.anchors}});
        break;
    case Tool::Line:
        if (inputs_.empty()) {
            inputs_.push_back(in);
            updatePrompt();
            return;
        }
        if (distance(toScreen(inputs_[0].at), toScreen(in.at)) < 1) {
            emit prompt(tr("The two points of a line are apart"));
            return;
        }
        made = core_.run("feature.create",
                         {{"type", "line"},
                          {"refs", {inputs_[0].value, in.value}}});
        break;
    case Tool::Circle: {
        if (inputs_.empty()) {
            inputs_.push_back(in);
            updatePrompt();
            return;
        }
        double r = distance(inputs_[0].at, in.at);
        if (r * view_.scale < 1) {
            emit prompt(tr("A circle has a radius"));
            return;
        }
        made = core_.run("feature.create",
                         {{"type", "circle"},
                          {"refs", {inputs_[0].value}},
                          {"params", {r}}});
        break;
    }
    }
    (void)made; // a failure is reported by the core's failed()
    finish();
}

void Viewer::finish()
{
    if (persistent_) {
        inputs_.clear();
        preview_.reset();
        picked_.clear();
        placing_ = false;
        resetOperation();
        updatePrompt();
        update();
    } else {
        setTool(Tool::Select);
    }
}

// @impl 0f87-6b19-a995-19de
void Viewer::mousePressEvent(QMouseEvent *e)
{
    setFocus();
    QPointF at = e->position();
    Qt::MouseButtons b = e->buttons();
    if ((b & Qt::MiddleButton) && (b & Qt::LeftButton)) {
        // Middle held, left dragged vertically: zoom.
        gesture_ = Gesture::Zoom;
        zoomAnchor_ = at;
        pressAt_ = at;
        gestureStart_ = view_;
    } else if ((b & Qt::MiddleButton) ||
               (space_ && e->button() == Qt::LeftButton)) {
        gesture_ = Gesture::Pan;
        pressAt_ = at;
        gestureStart_ = view_;
        setCursor(Qt::ClosedHandCursor);
    } else if (e->button() == Qt::LeftButton && inRuler(at)) {
        // @impl 0f87-6b19-e19a-87dc
        // A drag from a ruler drops a guide: from the left one a
        // vertical guide, from the top one a horizontal one.
        if (at.x() < kRuler && at.y() < kRuler)
            return; // the corner
        gesture_ = Gesture::Ruler;
        guideVertical_ = at.x() < kRuler;
        pressAt_ = at;
        setCursor(guideVertical_ ? Qt::SplitHCursor : Qt::SplitVCursor);
    } else if (e->button() == Qt::LeftButton) {
        gesture_ = Gesture::Click;
        pressAt_ = at;
    }
}

void Viewer::mouseMoveEvent(QMouseEvent *e)
{
    mouse_ = e->position();
    shift_ = e->modifiers() & Qt::ShiftModifier;
    if (gesture_ == Gesture::Pan) {
        QPointF d = mouse_ - pressAt_;
        ViewState v = gestureStart_;
        v.center = {v.center.x() - d.x() / v.scale,
                    v.center.y() + d.y() / v.scale};
        setView(v, false);
        return;
    }
    // @impl 0f87-6b19-dcd4-06fc
    // With Select, a press on geometry that moves a few pixels is a
    // drag: the feature, or the selection it is in, moves with the
    // mouse, and the rest follows as far as the constraints let it.
    // @impl 0f87-6b1a-4b77-d8f3
    const double dragAt = ViewSettings::current().dragDistance;
    if (gesture_ == Gesture::Click && tool_ == Tool::Select &&
        distance(mouse_, pressAt_) > dragAt) {
        // Geometry and guides move; constraints and annotations do not.
        auto movable = [](const Shape *s) {
            return s && (s->role == "geometry" || s->role == "guide");
        };
        std::string id = featureAt(pressAt_);
        const Shape *s = core_.shape(id);
        // @impl 0f87-6b1a-5053-1bf6
        // A note's leader or text: dragged to a new place.
        const json props =
            s ? s->data.value("props", json::object()) : json::object();
        std::string place = props.contains("leader")     ? "leader"
                            : props.contains("position") ? "position"
                                                         : "";
        if (s && !movable(s) && !place.empty() && props[place].is_array()) {
            noteId_ = id;
            noteKey_ = place;
            noteFrom_ = {props[place][0].get<double>(),
                         props[place][1].get<double>()};
            gesture_ = Gesture::NoteDrag;
            dragRecorded_ = false;
            core_.holdRequests(true);
            setCursor(Qt::SizeAllCursor);
        } else if (movable(s)) {
            dragIds_.clear();
            if (core_.selected(id)) {
                for (const std::string &k : core_.selection())
                    if (movable(core_.shape(k)))
                        dragIds_.push_back(k);
            } else {
                dragIds_ = {id};
            }
            gesture_ = Gesture::Drag;
            dragRecorded_ = false;
            guideId_.clear();
            if (s->kind == Shape::Kind::Guide) {
                guideId_ = id;
                guideFrom_ = s->position;
            }
            // Its moves undo one another: no script in between.
            core_.holdRequests(true);
            setCursor(Qt::SizeAllCursor);
        } else {
            // @impl 0f87-6b1a-4f8d-740f
            // On nothing movable: a box. Dragged to the right it takes
            // what is wholly inside; to the left, what it touches.
            gesture_ = Gesture::Box;
        }
    }
    // @impl 0f87-6b19-fc44-7cc4
    // Drawing a polyline, a press dragged makes the next element an arc.
    if (gesture_ == Gesture::Click && tool_ == Tool::Polyline &&
        distance(mouse_, pressAt_) > dragAt)
        gesture_ = Gesture::PolyDrag;
    if (gesture_ == Gesture::PolyDrag || gesture_ == Gesture::Box) {
        update();
        return;
    }
    if (gesture_ == Gesture::Drag) {
        dragTo(mouse_, shift_);
        return;
    }
    if (gesture_ == Gesture::NoteDrag) {
        dragNote(mouse_, e->modifiers() & Qt::ShiftModifier);
        return;
    }
    if (gesture_ == Gesture::Ruler) {
        emit moved(toWorld(mouse_));
        update();
        return;
    }
    if (gesture_ == Gesture::Zoom) {
        // Dragging down zooms in, up zooms out.
        double dy = mouse_.y() - pressAt_.y();
        pressAt_ = mouse_;
        zoomAt(zoomAnchor_, std::exp(dy * 0.01), false);
        return;
    }
    emit moved(toWorld(mouse_));
    pickPreview_.reset();
    if (tool_ == Tool::Plugin) {
        if (!placing_)
            pickPreview_ = pick(mouse_); // looks too
        else
            look(mouse_);
    } else if (tool_ != Tool::Select) {
        preview_ = inputAt(mouse_, shift_); // looks too
    } else {
        look(mouse_);
    }
    hoverId_.clear();
    if (tool_ == Tool::Select)
        hoverId_ = featureAt(mouse_);
    else if (picksFeatures())
        hoverId_ = !openingKind().empty() ? std::string() // a preview
                   : tool_ == Tool::Wall ? wallLineAt(mouse_)
                   : tool_ == Tool::Symmetry && !opIdsDone_
                       ? featureAt(mouse_)
                   : target_.empty() && tool_ != Tool::Symmetry
                       ? curveAt(mouse_)
                       : cutterAt(mouse_);
    else if (tool_ == Tool::Plugin && pickPreview_)
        hoverId_ = pickPreview_->id;
    else if (tool_ != Tool::Plugin &&
             under_.candidates.front().kind == Candidate::Kind::On &&
             !under_.features.empty())
        hoverId_ = under_.features.front();
    // The status bar names what a click would take.
    QString what;
    if (tool_ == Tool::Select || tool_ == Tool::Plugin) {
        if (const Shape *s = core_.shape(hoverId_))
            what = s->problem.isEmpty() ? s->label()
                                        : s->label() + ": " + s->problem;
        else if (pickPreview_)
            what = tr("point");
    } else if (under_.candidates.front().kind != Candidate::Kind::Free) {
        const Candidate &c = under_.candidates.front();
        static const char *kinds[] = {"", "", "intersection ", "on ", ""};
        what = kinds[int(c.kind)] + c.label;
    }
    emit hovered(what);
    update();
}

void Viewer::mouseReleaseEvent(QMouseEvent *e)
{
    Gesture g = gesture_;
    if (e->buttons() != Qt::NoButton && g == Gesture::Zoom)
        return; // one of the two buttons is still held
    gesture_ = Gesture::None;
    if (g == Gesture::Pan || g == Gesture::Zoom) {
        // One step of the view's history for the whole gesture.
        if (!(gestureStart_ == view_)) {
            undo_.push_back(gestureStart_);
            redo_.clear();
            emit viewChanged();
        }
        restoreCursor();
        return;
    }
    if (g == Gesture::Drag || g == Gesture::NoteDrag) {
        guideId_.clear();
        core_.holdRequests(false);
        restoreCursor();
        return;
    }
    if (g == Gesture::Box) {
        selectBox(pressAt_, e->position(),
                  e->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier));
        update();
        return;
    }
    if (g == Gesture::PolyDrag) {
        clickPolyline(inputAt(pressAt_, e->modifiers() & Qt::ShiftModifier),
                      true, toWorld(e->position()) - toWorld(pressAt_));
        update();
        return;
    }
    if (g == Gesture::Ruler) {
        restoreCursor();
        mouse_ = e->position();
        shift_ = e->modifiers() & Qt::ShiftModifier;
        if (!inRuler(mouse_)) { // dropped back on a ruler: nothing
            QPointF w = leaderAt(mouse_);
            core_.run("feature.create",
                      {{"type", "guide"},
                       {"params", {guideVertical_ ? w.x() : w.y()}},
                       {"props", {{"orientation", guideVertical_
                                                      ? "vertical"
                                                      : "horizontal"}}}});
        }
        update();
        return;
    }
    if (g == Gesture::Click && e->button() == Qt::LeftButton)
        click(e->position(), e->modifiers());
}

// @impl 0f87-6b19-dcd4-06fc
void Viewer::dragTo(QPointF screen, bool snap)
{
    // Each move starts again from where the drag began: the last one is
    // undone first, so the whole drag is one step of the history, and
    // every solve starts from the same drawing.
    if (dragRecorded_)
        core_.run("edit.undo");
    QPointF d = toWorld(screen) - toWorld(pressAt_);
    // @impl 0f87-6b1a-7566-cd71
    // A guide taken with shift lands where the core quantizes an input:
    // the rest of the selection moves by as much.
    const Shape *guide = core_.shape(guideId_);
    if (guide && snap) {
        double to = guideFrom_ + (guide->vertical ? d.x() : d.y());
        if (auto r = core_.run("input.snap", {{"at", {to, to}}}))
            to = (*r)["at"][guide->vertical ? 0 : 1].get<double>();
        (guide->vertical ? d.rx() : d.ry()) = to - guideFrom_;
    }
    json ids = json::array();
    for (const std::string &id : dragIds_)
        ids.push_back(id);
    std::uint64_t before = core_.version();
    core_.run("feature.move", {{"ids", ids}, {"by", {d.x(), d.y()}}});
    dragRecorded_ = core_.version() != before;
    update();
}

// @impl 0f87-6b1a-5053-1bf6
void Viewer::dragNote(QPointF screen, bool snap)
{
    // As dragTo: one step of the history for the whole drag.
    if (dragRecorded_)
        core_.run("edit.undo");
    QPointF at = noteFrom_ + toWorld(screen) - toWorld(pressAt_);
    if (snap) // shift: where the core quantizes it
        if (auto r = core_.run("input.snap", {{"at", {at.x(), at.y()}}}))
            at = {(*r)["at"][0].get<double>(), (*r)["at"][1].get<double>()};
    std::uint64_t before = core_.version();
    core_.run("feature.set",
              {{"id", noteId_}, {"props", {{noteKey_, {at.x(), at.y()}}}}});
    dragRecorded_ = core_.version() != before;
    update();
}

void Viewer::mouseDoubleClickEvent(QMouseEvent *e)
{
    // The first click of the two took the last input; the second ends.
    bool ends = tool_ == Tool::Polyline ||
                (tool_ == Tool::Split && !target_.empty()) ||
                (tool_ == Tool::Symmetry && !opIdsDone_);
    if (e->button() == Qt::LeftButton && ends) {
        gesture_ = Gesture::None;
        complete();
        return;
    }
    QWidget::mouseDoubleClickEvent(e);
}

void Viewer::wheelEvent(QWheelEvent *e)
{
    double steps = e->angleDelta().y() / 120.0;
    if (steps == 0)
        return;
    // A run of wheel steps is one step of the view's history.
    bool record = !wheelTimer_.isValid() || wheelTimer_.elapsed() > 500;
    wheelTimer_.restart();
    zoomAt(e->position(), std::pow(1.2, steps), record);
}

void Viewer::keyPressEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Escape) {
        setTool(Tool::Select);
        emit escaped();
    } else if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) {
        complete();
    } else if (e->key() == Qt::Key_Space && !e->isAutoRepeat()) {
        space_ = true;
        setCursor(Qt::OpenHandCursor);
    } else if (e->key() == Qt::Key_Shift) {
        shift_ = true;
        if (tool_ != Tool::Select && tool_ != Tool::Plugin)
            preview_ = inputAt(mouse_, true);
        update();
    } else {
        QWidget::keyPressEvent(e);
    }
}

void Viewer::keyReleaseEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Space && !e->isAutoRepeat()) {
        space_ = false;
        restoreCursor();
    } else if (e->key() == Qt::Key_Shift) {
        shift_ = false;
        if (tool_ != Tool::Select && tool_ != Tool::Plugin)
            preview_ = inputAt(mouse_, false);
        update();
    } else {
        QWidget::keyReleaseEvent(e);
    }
}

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
                      .arg(view_.center.x(), 0, 'g', 17)
                      .arg(view_.center.y(), 0, 'g', 17)
                      .arg(view_.scale, 0, 'g', 17)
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
    QPointF w0 = toWorld({0, double(height())});
    QPointF w1 = toWorld({double(width()), 0});
    int k = int(std::floor(std::log10(least / view_.scale)));
    // A line of a level used to be drawn by every finer level too: its
    // opacity is what those draws gave, so the grid looks the same.
    auto drawn = [&](int level) {
        const double step = std::pow(10.0, level);
        return step * view_.scale >= least &&
               (w1.x() - w0.x()) / step <= 2000;
    };
    auto opacity = [&](int level) {
        double px = std::pow(10.0, level) * view_.scale;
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
                double sx = snap(toScreen({i * step, 0}).x());
                lines.append(QRectF(sx, 0, thin, height()));
            }
        for (double i = std::ceil(w0.y() / step); i * step <= w1.y(); ++i)
            if (!onCoarser(i)) {
                double sy = snap(toScreen({0, i * step}).y());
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

namespace graphics {

Qt::PenStyle penStyle(const QString &line)
{
    if (line == "dash")
        return Qt::DashLine;
    if (line == "dot")
        return Qt::DotLine;
    if (line == "dash-dot")
        return Qt::DashDotLine;
    if (line == "dash-dot-dot")
        return Qt::DashDotDotLine;
    return Qt::SolidLine;
}

void drawPoint(QPainter &p, QPointF c, const QString &symbol, double size,
               const QColor &color, double width)
{
    const double h = size / 2;
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(color, width));
    if (symbol == "dot" || symbol == "big-dot") {
        // A small dot is a third of the size, a big one all of it.
        const double r = symbol == "dot" ? std::max(1.0, size / 6) : h;
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawEllipse(c, r, r);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(color, width)); // for the name next to it
    } else if (symbol == "circle") {
        p.drawEllipse(c, h, h);
    } else if (symbol == "square") {
        p.drawRect(QRectF(c.x() - h, c.y() - h, size, size));
    } else if (symbol == "plus") {
        p.drawLine(c + QPointF(-h, 0), c + QPointF(h, 0));
        p.drawLine(c + QPointF(0, -h), c + QPointF(0, h));
    } else { // a cross
        p.drawLine(c + QPointF(-h, -h), c + QPointF(h, h));
        p.drawLine(c + QPointF(-h, h), c + QPointF(h, -h));
    }
}

} // namespace graphics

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

void Viewer::drawShape(QPainter &p, const Shape &s, const EntityStyle &look,
                       bool chosen, bool label)
{
    const QColor &color = look.color;
    const double thick = look.width;
    p.setPen(QPen(color, thick, graphics::penStyle(look.line)));
    p.setBrush(Qt::NoBrush);
    switch (s.kind) {
    case Shape::Kind::Point: {
        QPointF c = toScreen(s.a);
        const Shape::Graphics &g = s.graphics;
        // @impl 0f87-6b1c-3f2d-be22
        // Its marker annotation: a symbol at an offset, in pixels or
        // drawing units, a leader to it if wanted.
        if (const SymbolArt *art = symbolArt(core_, g.annotation.symbol)) {
            const auto &a = g.annotation;
            const QPointF at =
                a.drawingUnit
                    ? toScreen(s.a + a.offset)
                    : c + QPointF(a.offset.x(), -a.offset.y());
            const double size =
                a.drawingUnit ? a.size * view_.scale : a.size;
            drawSymbol(p, *art, at, size, color, 1);
            if (a.leader) {
                // From the point to where it meets what the symbol
                // draws (its ink's box); to the symbol's center if not.
                const double k =
                    size / std::max(art->box.width(), art->box.height());
                const QRectF ink(at + (art->ink.topLeft() -
                                       art->box.center()) * k,
                                 art->ink.size() * k);
                const QPointF d = at - c;
                double enter = 0, leave = 1; // Liang-Barsky
                auto clip = [&](double q, double r) {
                    if (std::abs(q) < 1e-12)
                        return r >= 0;
                    double t = r / q;
                    if (q < 0)
                        enter = std::max(enter, t);
                    else
                        leave = std::min(leave, t);
                    return enter <= leave;
                };
                const bool meets =
                    clip(-d.x(), c.x() - ink.left()) &&
                    clip(d.x(), ink.right() - c.x()) &&
                    clip(-d.y(), c.y() - ink.top()) &&
                    clip(d.y(), ink.bottom() - c.y());
                const QPointF end = meets ? c + d * enter : at;
                if (QLineF(c, end).length() > 2) {
                    p.setPen(QPen(color, 1));
                    p.drawLine(c, end);
                }
            }
        }
        // Its name, beside a symbol of that size.
        auto name = [&](double size) {
            const QFont was = p.font();
            p.setFont(graphics::textFont(look, was));
            p.drawText(c + QPointF(size / 2 + 2, -size / 2 - 2), s.name);
            p.setFont(was);
        };
        const SymbolArt *marker =
            g.point == "svg" ? symbolArt(core_, g.marker) : nullptr;
        if (marker) {
            const double size =
                (g.size > 0 ? g.size
                            : 3 * defaultStyle(Entity::Point).size) +
                (chosen ? 2 : 0);
            drawSymbol(p, *marker, c, size, color,
                       g.width > 0 ? std::max(1.0, g.width / 2) : 1);
            if (label && !s.anonymous) {
                p.setPen(QPen(color, thick));
                name(size);
            }
        } else if (s.anonymous && g.point.isEmpty() && g.size <= 0) {
            p.setPen(Qt::NoPen);
            p.setBrush(color);
            p.drawEllipse(c, thick + 0.5, thick + 0.5);
        } else {
            // Its symbol, its size: what is unset, the default's.
            const double size = look.size + (chosen ? 2 : 0);
            graphics::drawPoint(p, c, look.point, size, color, thick);
            if (label && !s.anonymous)
                name(size);
        }
        break;
    }
    case Shape::Kind::Line: {
        QPointF a = toScreen(s.a), b = toScreen(s.b);
        if (s.infinite) {
            QPointF d = b - a;
            double n = plane::length(d);
            if (n < 1e-9)
                break;
            QSizeF size = area();
            double far = 4 * (size.width() + size.height()) +
                         distance(a, QPointF(size.width(), size.height()) /
                                         2);
            d /= n;
            a -= d * far;
            b = a + d * (2 * far);
        }
        p.drawLine(a, b);
        break;
    }
    case Shape::Kind::Circle:
    case Shape::Kind::Arc: {
        QPointF c = toScreen(s.a);
        double r = s.radius * view_.scale;
        QRectF box(c.x() - r, c.y() - r, 2 * r, 2 * r);
        if (s.kind == Shape::Kind::Circle) {
            p.drawEllipse(box);
        } else {
            QPainterPath path;
            path.arcMoveTo(box, s.start);
            path.arcTo(box, s.start, s.sweep);
            p.drawPath(path);
        }
        break;
    }
    case Shape::Kind::Guide: {
        if (s.vertical) {
            double x = toScreen({s.position, 0}).x();
            p.drawLine(QPointF(x, 0), QPointF(x, height()));
        } else {
            double y = toScreen({0, s.position}).y();
            p.drawLine(QPointF(0, y), QPointF(width(), y));
        }
        break;
    }
    case Shape::Kind::Other:
        break;
    }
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
    // @impl 0f87-6b1a-a49c-c727
    // The hidden world, tinted, so that it is not taken for the other.
    if (core_.showing().hidden) {
        p.fillRect(rect(), palette::hiddenWorld);
        QColor ink = palette::hiddenWorld;
        ink.setAlpha(255);
        p.setPen(ink.darker(160));
        p.drawText(rect().adjusted(0, 0, -10, -8),
                   Qt::AlignRight | Qt::AlignBottom, tr("Hidden elements"));
    }

    // @impl 0f87-6b19-a995-19de
    // The origin reference, red; its point and axes are selectable.
    QPointF o = toScreen({0, 0});
    const double arm = kOriginArm;
    auto framePen = [&](const char *id) {
        QColor c = frameColor(id);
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

    // @impl 0f87-6b19-fa5e-d130
    // Other tabs' geometry first, faint, as construction lines without
    // names: there to snap and constrain to. Hidden layers do not show,
    // in any tab.
    for (const Shape &s : core_.shapes())
        if (s.active && !core_.onActiveTab(s) && core_.shown(s) &&
            s.role == "geometry" && core_.showing().otherTabs)
            drawShape(p, s, {palette::otherTab, "dash", 1, "cross", 8},
                      false, false);

    // The active tab, its layers from the bottom of the list up, so
    // that the top one is drawn over the rest; in each, guides under
    // the rest, points over it; inactive features hidden.
    std::vector<const Shape *> order;
    for (const Shape &s : core_.shapes())
        if (s.active && core_.onActiveTab(s) && core_.shown(s))
            order.push_back(&s);
    std::stable_sort(order.begin(), order.end(),
                     [this](const Shape *a, const Shape *b) {
                         return core_.layerRank(*a) > core_.layerRank(*b);
                     });
    for (int pass = 0; pass < 3; ++pass) {
        if (pass == 1) {
            drawWalls(p, order);
            drawOpenings(p, order);
        }
        for (const Shape *shape : order) {
            const Shape &s = *shape;
            int want = s.kind == Shape::Kind::Guide   ? 0
                       : s.kind == Shape::Kind::Point ? 2
                                                      : 1;
            if (want != pass)
                continue;
            // @impl 0f87-6b19-b088-ecd0
            // Selected in purple; what a click would take, and what a
            // tool took, in blue.
            bool chosen = core_.selected(s.id);
            bool pre = s.id == hoverId_;
            for (const Picked &k : picked_)
                pre = pre || k.id == s.id;
            pre = pre || s.id == target_ || s.id == cutter_ ||
                  std::find(opIds_.begin(), opIds_.end(), s.id) !=
                      opIds_.end();
            // @impl 0f87-6b1c-26e7-7408
            // Its own color and width; selected or about to be, the
            // selection's color, a little wider.
            EntityStyle look = lookOf(s);
            // @impl 0f87-6b22-88ef-7110
            // A wall's face is part of the outline, unless it is what
            // a click would take.
            if (s.face && !chosen && !pre)
                continue;
            if (chosen || pre) {
                look.color = pre ? palette::hover : palette::selected;
                look.width = std::max(2.0, look.width + 1);
            }
            drawShape(p, s, look, chosen || pre);
        }
    }

    // @impl 0f87-6b19-b5f8-d7f9
    // Constraints and annotations over the geometry.
    noteHits_.clear();
    for (const Shape *s : order)
        if (s->role == "constraint" || s->role == "annotation")
            drawNote(p, *s);

    // A plugin tool: the point it would take, and where its note goes.
    if (tool_ == Tool::Plugin) {
        p.setPen(QPen(palette::hover, 1.5));
        p.setBrush(Qt::NoBrush);
        if (pickPreview_ && pickPreview_->kind == "point") {
            QPointF c = toScreen(pickPreview_->at);
            p.drawRect(QRectF(c.x() - 5, c.y() - 5, 10, 10));
        }
        for (const Picked &k : picked_)
            if (k.kind == "point") {
                QPointF c = toScreen(k.at);
                p.drawEllipse(c, 4, 4);
            }
        drawPreviewNote(p);
    }

    // The command's preview and the snap, in blue.
    p.setPen(QPen(palette::hover, 1.2, Qt::DashLine));
    p.setBrush(Qt::NoBrush);
    if (preview_ && !inputs_.empty()) {
        QPointF a = toScreen(inputs_[0].at), b = toScreen(preview_->at);
        if (tool_ == Tool::Line) {
            p.drawLine(a, b);
        } else if (tool_ == Tool::Circle) {
            double r = distance(a, b);
            p.drawEllipse(a, r, r);
        }
    }
    // The snap: a square on a point or vertex, a cross on a crossing,
    // a ring on a curve.
    drawToolPreview(p);
    drawOpeningPreview(p);
    if (tool_ != Tool::Select && !picksFeatures() && preview_ &&
        preview_->kind != Candidate::Kind::Free) {
        p.setPen(QPen(palette::hover, 1.5));
        p.setBrush(Qt::NoBrush);
        QPointF c = toScreen(preview_->at);
        switch (preview_->kind) {
        case Candidate::Kind::Intersection:
            p.drawLine(c + QPointF(-6, -6), c + QPointF(6, 6));
            p.drawLine(c + QPointF(-6, 6), c + QPointF(6, -6));
            break;
        case Candidate::Kind::On:
            p.drawEllipse(c, 4, 4);
            break;
        default:
            p.drawRect(QRectF(c.x() - 5, c.y() - 5, 10, 10));
        }
    }

    // Fixed on the screen, over everything: the guide a ruler drag
    // drops, the axis overlay, the rulers.
    drawGuidePreview(p);
    drawGuideValue(p);
    drawBox(p);
    drawAxisOverlay(p);
    drawRulers(p);
    if (profile)
        std::fprintf(stderr, "draftpad: %s frame %.2f ms\n",
                     gpu_ ? "gpu" : "cpu", frame.nsecsElapsed() / 1e6);
}
