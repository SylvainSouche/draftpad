// The mouse and the keys: pans, zooms, drags and clicks.
#include "ToolController.h"

#include "Graphics.h"
#include "Plane.h"
#include "Settings.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

using json = nlohmann::json;

using plane::distance;

namespace {

/// Whether a drag moves a shape: geometry and guides, not constraints and
/// annotations.
bool movable(const Shape *s)
{
    return s && (s->role == "geometry" || s->role == "guide");
}

} // namespace

// --- the view gesture --------------------------------------------------

// @impl 0f87-6b1a-9fc4-16f8
// One gesture: the pan button (middle, or left with space at the start)
// starts, pans and ends it; the other button held meanwhile zooms about
// where it went down, and pans again once released.
bool ToolController::viewGesture() const
{
    return now_.gesture == Gesture::Pan || now_.gesture == Gesture::Zoom;
}

void ToolController::startPan(QPointF at)
{
    now_.gesture = Gesture::Pan;
    now_.pressAt = at;
    panStart_ = port_.state();
    emit cursorChanged(Qt::ClosedHandCursor);
}

void ToolController::endPan()
{
    // One step of the view's history for the whole gesture.
    now_.gesture = Gesture::None;
    panButton_ = Qt::NoButton;
    port_.recordFrom(gestureStart_);
    restoreCursor();
}

// --- the mouse -------------------------------------------------------

// @impl 0f87-6b19-a995-19de
void ToolController::mousePress(const QMouseEvent &e)
{
    const QPointF at = e.position();
    const bool alone = e.buttons() == Qt::MouseButtons(e.button());
    if (now_.gesture != Gesture::None && !alone) {
        // A button more, during a gesture: it zooms a view gesture, and
        // is nothing to the others.
        if (viewGesture() &&
            (e.button() == Qt::LeftButton ||
             e.button() == Qt::MiddleButton)) {
            now_.gesture = Gesture::Zoom;
            zoomAnchor_ = now_.pressAt = at;
        }
        return;
    }
    if (now_.gesture == Gesture::Drag || now_.gesture == Gesture::NoteDrag)
        endDrag(); // its release went elsewhere
    if (e.button() == Qt::MiddleButton ||
        (space_ && e.button() == Qt::LeftButton)) {
        panButton_ = e.button();
        gestureStart_ = port_.state();
        startPan(at);
    } else if (e.button() == Qt::LeftButton && marks::inRuler(at)) {
        // @impl 0f87-6b19-e19a-87dc
        // A drag from a ruler drops a guide: from the left one a
        // vertical guide, from the top one a horizontal one.
        if (at.x() < marks::kRuler && at.y() < marks::kRuler)
            return; // the corner
        now_.gesture = Gesture::Ruler;
        now_.guideVertical = at.x() < marks::kRuler;
        now_.pressAt = at;
        emit cursorChanged(now_.guideVertical ? Qt::SplitHCursor
                                              : Qt::SplitVCursor);
    } else if (e.button() == Qt::LeftButton) {
        now_.gesture = Gesture::Click;
        now_.pressAt = at;
    }
}

void ToolController::mouseMove(const QMouseEvent &e)
{
    now_.mouse = e.position();
    shift_ = e.modifiers() & Qt::ShiftModifier;
    // @impl 0f87-6b1a-4b77-d8f3
    if (now_.gesture == Gesture::Click &&
        distance(now_.mouse, now_.pressAt) >
            ViewSettings::current().dragDistance)
        startDrag();
    switch (now_.gesture) {
    case Gesture::Pan: {
        const QPointF d = now_.mouse - now_.pressAt;
        ViewState v = panStart_;
        v.center += QPointF(-d.x(), d.y()) / v.scale;
        port_.set(v, false);
        return;
    }
    case Gesture::Zoom: {
        // Dragging down zooms in, up zooms out.
        const double dy = now_.mouse.y() - now_.pressAt.y();
        now_.pressAt = now_.mouse;
        port_.zoomAt(zoomAnchor_, std::exp(dy * 0.01), false);
        return;
    }
    case Gesture::PolyDrag:
    case Gesture::Box:
        emit changed();
        return;
    case Gesture::Drag:
        dragTo(now_.mouse, shift_);
        return;
    case Gesture::NoteDrag:
        dragNote(now_.mouse, shift_);
        return;
    case Gesture::Ruler:
        emit moved(port_.toWorld(now_.mouse));
        emit changed();
        return;
    case Gesture::None:
    case Gesture::Click:
        hover();
        return;
    }
}

void ToolController::mouseRelease(const QMouseEvent &e)
{
    const QPointF at = e.position();
    shift_ = e.modifiers() & Qt::ShiftModifier;
    if (viewGesture()) {
        if (e.button() == panButton_ || e.buttons() == Qt::NoButton)
            endPan();
        else if (now_.gesture == Gesture::Zoom)
            startPan(at);
        return;
    }
    if (e.button() != Qt::LeftButton)
        return; // the left one, still held, has a gesture to end
    const Gesture g = now_.gesture;
    if (g == Gesture::Ruler)
        now_.mouse = at;
    now_.gesture = Gesture::None;
    switch (g) {
    case Gesture::Drag:
    case Gesture::NoteDrag:
        endDrag();
        return;
    case Gesture::Box:
        selectBox(now_.pressAt, at,
                  e.modifiers() & (Qt::ShiftModifier | Qt::ControlModifier));
        break;
    case Gesture::PolyDrag:
        clickPolyline(inputAt(now_.pressAt, shift_), true,
                      port_.toWorld(at) - port_.toWorld(now_.pressAt));
        break;
    case Gesture::Ruler:
        dropGuide();
        break;
    case Gesture::Click:
        click(at, e.modifiers());
        return;
    default:
        return;
    }
    emit changed();
}

bool ToolController::mouseDoubleClick(const QMouseEvent &e)
{
    // The first click of the two took the last input; the second ends.
    const bool ends = now_.tool == Tool::Polyline ||
                      (now_.tool == Tool::Split && !now_.target.empty()) ||
                      (now_.tool == Tool::Symmetry && !opIdsDone_);
    if (e.button() != Qt::LeftButton || !ends)
        return false;
    now_.gesture = Gesture::None;
    complete();
    return true;
}

// @impl 0f87-6b1f-f7f9-6342
bool ToolController::contextClick()
{
    // A right click ends a polyline at the last point made; nothing is
    // added where it is.
    if (now_.tool != Tool::Polyline || now_.inputs.empty())
        return false;
    complete();
    return true;
}

void ToolController::wheel(const QWheelEvent &e)
{
    const double steps = e.angleDelta().y() / 120.0;
    if (steps == 0)
        return;
    // A run of wheel steps is one step of the view's history.
    const bool record = !wheelTimer_.isValid() || wheelTimer_.elapsed() > 500;
    wheelTimer_.restart();
    port_.zoomAt(e.position(), std::pow(1.2, steps), record);
}

// --- the keys --------------------------------------------------------

bool ToolController::keyPress(const QKeyEvent &e)
{
    switch (e.key()) {
    case Qt::Key_Escape:
        setTool(Tool::Select);
        emit escaped();
        return true;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        complete();
        return true;
    case Qt::Key_Space:
        if (e.isAutoRepeat())
            return false;
        space_ = true;
        if (now_.gesture == Gesture::None)
            emit cursorChanged(Qt::OpenHandCursor);
        return true;
    case Qt::Key_Shift:
        setShift(true);
        return true;
    default:
        return false;
    }
}

bool ToolController::keyRelease(const QKeyEvent &e)
{
    if (e.key() == Qt::Key_Space && !e.isAutoRepeat()) {
        space_ = false;
        if (now_.gesture == Gesture::None)
            restoreCursor();
        return true;
    }
    if (e.key() == Qt::Key_Shift) {
        setShift(false);
        return true;
    }
    return false;
}

void ToolController::setShift(bool down)
{
    shift_ = down;
    if (now_.tool != Tool::Select && now_.tool != Tool::Plugin)
        now_.preview = inputAt(now_.mouse, down);
    emit changed();
}

// --- what is hovered -------------------------------------------------

void ToolController::hover()
{
    emit moved(port_.toWorld(now_.mouse));
    now_.pickPreview.reset();
    if (now_.tool == Tool::Plugin && !now_.placing)
        now_.pickPreview = pick(now_.mouse); // looks too
    else if (now_.tool == Tool::Plugin || now_.tool == Tool::Select)
        look(now_.mouse);
    else
        now_.preview = inputAt(now_.mouse, shift_); // looks too
    now_.hoverId = hoveredFeature();
    emit hovered(hoveredName());
    emit changed();
}

std::string ToolController::hoveredFeature()
{
    if (now_.tool == Tool::Select)
        return featureAt(now_.mouse);
    if (now_.tool == Tool::Plugin)
        return now_.pickPreview ? now_.pickPreview->id : std::string();
    if (!picksFeatures()) {
        // What a point input would be on.
        const bool on =
            under_.candidates.front().kind == Candidate::Kind::On &&
            !under_.features.empty();
        return on ? under_.features.front() : std::string();
    }
    if (!openingKind().empty())
        return std::string(); // it has a preview
    if (now_.tool == Tool::Wall)
        return wallLineAt(now_.mouse);
    if (now_.tool == Tool::Symmetry)
        return opIdsDone_ ? cutterAt(now_.mouse) : featureAt(now_.mouse);
    return now_.target.empty() ? curveAt(now_.mouse) : cutterAt(now_.mouse);
}

QString ToolController::hoveredName() const
{
    // The status bar names what a click would take.
    if (now_.tool == Tool::Select || now_.tool == Tool::Plugin) {
        if (const Shape *s = core_.shape(now_.hoverId))
            return s->problem.isEmpty() ? s->label()
                                        : s->label() + ": " + s->problem;
        return now_.pickPreview ? tr("point") : QString();
    }
    const Candidate &c = under_.candidates.front();
    switch (c.kind) {
    case Candidate::Kind::Free:
        return QString();
    case Candidate::Kind::Intersection:
        return "intersection " + c.label;
    case Candidate::Kind::On:
        return "on " + c.label;
    default:
        return c.label;
    }
}

// --- drags -----------------------------------------------------------

void ToolController::startDrag()
{
    // @impl 0f87-6b19-fc44-7cc4
    // Drawing a polyline, a press dragged makes the next element an arc.
    if (now_.tool == Tool::Polyline)
        now_.gesture = Gesture::PolyDrag;
    if (now_.tool != Tool::Select)
        return;
    // @impl 0f87-6b19-dcd4-06fc
    // With Select, a press on geometry that moves a few pixels is a
    // drag: the feature, or the selection it is in, moves with the
    // mouse, and the rest follows as far as the constraints let it.
    const std::string id = featureAt(now_.pressAt);
    const Shape *s = core_.shape(id);
    // @impl 0f87-6b1a-5053-1bf6
    // A note's leader or text: dragged to a new place.
    std::string place;
    std::optional<QPointF> placed;
    for (const char *key : {"leader", "position"})
        if (s && !placed && (placed = s->placeProp(key)))
            place = key;
    if (s && !placed && s->type == "text") { // at the origin
        place = "position";
        placed = QPointF(0, 0);
    }
    if (movable(s)) {
        now_.gesture = Gesture::Drag;
        dragIds_ = {id};
        if (core_.selected(id)) {
            dragIds_.clear();
            for (const std::string &k : core_.selection())
                if (movable(core_.shape(k)))
                    dragIds_.push_back(k);
        }
        if (s->kind == Shape::Kind::Guide) {
            guideId_ = id;
            guideFrom_ = s->position;
        }
    } else if (placed) {
        now_.gesture = Gesture::NoteDrag;
        noteId_ = id;
        noteKey_ = place;
        noteFrom_ = *placed;
    } else {
        // @impl 0f87-6b1a-4f8d-740f
        // On nothing movable: a box. Dragged to the right it takes
        // what is wholly inside; to the left, what it touches.
        now_.gesture = Gesture::Box;
        return;
    }
    dragRecorded_ = false;
    // Its moves undo one another: no script in between.
    core_.holdRequests(true);
    emit cursorChanged(Qt::SizeAllCursor);
}

void ToolController::endDrag()
{
    guideId_.clear();
    core_.holdRequests(false);
    restoreCursor();
}

// @impl 0f87-6b19-dcd4-06fc
void ToolController::dragTo(QPointF screen, bool snapped)
{
    // Each move starts again from where the drag began: the last one is
    // undone first, so the whole drag is one step of the history, and
    // every solve starts from the same drawing.
    if (dragRecorded_)
        core_.run("edit.undo");
    QPointF d = port_.toWorld(screen) - port_.toWorld(now_.pressAt);
    // @impl 0f87-6b1a-7566-cd71
    // A guide taken with shift lands where the core quantizes an input:
    // the rest of the selection moves by as much.
    const Shape *guide = core_.shape(guideId_);
    if (guide && snapped) {
        const double to =
            guideFrom_ + (guide->vertical ? d.x() : d.y());
        const QPointF at = snap({{"at", {to, to}}}).value_or(QPointF(to, to));
        if (guide->vertical)
            d.setX(at.x() - guideFrom_);
        else
            d.setY(at.y() - guideFrom_);
    }
    const std::uint64_t before = core_.version();
    core_.run("feature.move",
              {{"ids", json(dragIds_)}, {"by", {d.x(), d.y()}}});
    dragRecorded_ = core_.version() != before;
    emit changed();
}

// @impl 0f87-6b1a-5053-1bf6
void ToolController::dragNote(QPointF screen, bool snapped)
{
    // As dragTo: one step of the history for the whole drag.
    if (dragRecorded_)
        core_.run("edit.undo");
    QPointF at =
        noteFrom_ + port_.toWorld(screen) - port_.toWorld(now_.pressAt);
    if (snapped)
        at = snap({{"at", {at.x(), at.y()}}}).value_or(at);
    const std::uint64_t before = core_.version();
    core_.run("feature.set",
              {{"id", noteId_}, {"props", {{noteKey_, {at.x(), at.y()}}}}});
    dragRecorded_ = core_.version() != before;
    emit changed();
}

// --- guides ----------------------------------------------------------

void ToolController::dropGuide()
{
    restoreCursor();
    if (marks::inRuler(now_.mouse))
        return; // dropped back on a ruler: nothing
    const QPointF w = leaderAt(now_.mouse);
    const bool vertical = now_.guideVertical;
    core_.run("feature.create",
              {{"type", "guide"},
               {"params", {vertical ? w.x() : w.y()}},
               {"props",
                {{"orientation", vertical ? "vertical" : "horizontal"}}}});
}

// @impl 0f87-6b1a-7566-cd71
std::optional<std::pair<bool, double>> ToolController::movingGuide() const
{
    if (now_.gesture == Gesture::Ruler && !marks::inRuler(now_.mouse)) {
        const QPointF w = leaderAt(now_.mouse);
        return std::pair(now_.guideVertical,
                         now_.guideVertical ? w.x() : w.y());
    }
    if (const Shape *g = core_.shape(guideId_);
        g && now_.gesture == Gesture::Drag)
        return std::pair(g->vertical, g->position);
    return std::nullopt;
}

QString ToolController::guideValueText() const
{
    const auto g = movingGuide();
    if (!g)
        return QString();
    // As many decimals as a pixel is worth, as in the status bar.
    const int d =
        std::clamp(int(std::ceil(-std::log10(1 / port_.scale()))), 0, 6);
    return QString("%1 = %2 %3")
        .arg(g->first ? "x" : "y")
        .arg(g->second, 0, 'f', d)
        .arg(core_.unit());
}
