// The state of the view and its history.
#include "ViewPort.h"

#include <algorithm>

namespace {

constexpr double kLeastScale = 1e-6, kMostScale = 1e7;
constexpr std::size_t kHistory = 200;

} // namespace

QPointF ViewPort::toWorld(QPointF s) const
{
    return {state_.center.x() + (s.x() - size_.width() / 2) / state_.scale,
            state_.center.y() - (s.y() - size_.height() / 2) / state_.scale};
}

QPointF ViewPort::toScreen(QPointF w) const
{
    return {size_.width() / 2 + (w.x() - state_.center.x()) * state_.scale,
            size_.height() / 2 - (w.y() - state_.center.y()) * state_.scale};
}

// @impl 0f87-6b19-a995-19de
void ViewPort::record(const ViewState &from)
{
    if (undo_.empty() || !(undo_.back() == from))
        undo_.push_back(from);
    if (undo_.size() > kHistory)
        undo_.erase(undo_.begin());
    redo_.clear();
}

void ViewPort::set(const ViewState &v, bool recorded)
{
    ViewState to = v;
    to.scale = std::clamp(to.scale, kLeastScale, kMostScale);
    if (to == state_)
        return;
    if (recorded)
        record(state_);
    state_ = to;
    emit changed();
}

// @impl 0f87-6b19-a995-19de
void ViewPort::zoomAt(QPointF s, double factor, bool recorded)
{
    const QPointF w = toWorld(s);
    ViewState v = state_;
    v.scale = std::clamp(state_.scale * factor, kLeastScale, kMostScale);
    // The drawing point under s stays under s.
    v.center = {w.x() - (s.x() - size_.width() / 2) / v.scale,
                w.y() + (s.y() - size_.height() / 2) / v.scale};
    set(v, recorded);
}

void ViewPort::zoom(double factor)
{
    zoomAt({size_.width() / 2, size_.height() / 2}, factor);
}

void ViewPort::fit(const QRectF &box, double fill)
{
    ViewState v = state_;
    v.center = box.center();
    // A lone point is shown at the current scale.
    if (box.width() >= 1e-9 || box.height() >= 1e-9)
        v.scale = fill * std::min(size_.width() / std::max(box.width(), 1e-3),
                                  size_.height() /
                                      std::max(box.height(), 1e-3));
    set(v);
}

// @impl 0f87-6b1a-4b77-d8f3
void ViewPort::setRatio(double ratio)
{
    ViewState v = state_;
    v.scale = ratio * paper_;
    set(v);
}

QString ViewPort::ratioText() const
{
    auto text = [](double x) {
        return QString::number(x, 'g', x >= 100 ? 4 : 3);
    };
    const double r = ratio();
    return r >= 1 ? text(r) + ":1" : "1:" + text(1 / r);
}

void ViewPort::recordFrom(const ViewState &start)
{
    if (start == state_)
        return;
    record(start);
    emit changed();
}

void ViewPort::undo()
{
    if (undo_.empty())
        return;
    redo_.push_back(state_);
    state_ = undo_.back();
    undo_.pop_back();
    emit changed();
}

void ViewPort::redo()
{
    if (redo_.empty())
        return;
    undo_.push_back(state_);
    state_ = redo_.back();
    redo_.pop_back();
    emit changed();
}
