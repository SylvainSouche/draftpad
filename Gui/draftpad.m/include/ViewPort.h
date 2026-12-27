/// @file ViewPort.h
/// The state of the view: what part of the drawing is looked at, and the
/// history of it. It knows nothing of widgets nor of the drawing: the
/// viewer paints through it, the tool controller reads places with it, and
/// the window's commands change it.
#pragma once

#include <QObject>
#include <QPointF>
#include <QRectF>
#include <QSizeF>
#include <QString>

#include <vector>

/// Where the view looks: the drawing point at its center, and pixels
/// per drawing unit.
struct ViewState {
    QPointF center;
    double scale = 4;
    bool operator==(const ViewState &o) const
    {
        return center == o.center && scale == o.scale;
    }
};

/// What part of the drawing is seen, on a surface of some size.
// @impl 0f87-6b30-e7c2-c61c
class ViewPort : public QObject {
    Q_OBJECT
public:
    explicit ViewPort(QObject *parent = nullptr) : QObject(parent) {}

    /// The size of the surface, in pixels (points, for a page).
    QSizeF size() const { return size_; }
    void setSize(QSizeF size) { size_ = size; }

    /// The drawing point at a place of the surface, and the reverse.
    QPointF toWorld(QPointF screen) const;
    QPointF toScreen(QPointF world) const;

    const ViewState &state() const { return state_; }
    double scale() const { return state_.scale; }
    /// Changes it; recorded in its own history unless not.
    void set(const ViewState &v, bool record = true);
    /// Back to the view of an empty drawing.
    void reset() { set(ViewState{}); }
    /// Zooms by a factor about a place of the surface, which stays put.
    void zoomAt(QPointF screen, double factor, bool record = true);
    /// Zooms by a factor about the center.
    void zoom(double factor);
    /// Shows a box of the drawing, filling a part of the surface, the
    /// rest a margin; a box of no size is centered, at the current scale.
    void fit(const QRectF &box, double fill = 0.85);

    /// @name The scale against paper
    /// @{
    /// Pixels per drawing unit at 1:1, which the surface knows.
    void setPaperScale(double pixels) { paper_ = pixels; }
    /// The ratio of the view to the real size, and set as one, about
    /// the center.
    double ratio() const { return state_.scale / paper_; }
    void setRatio(double ratio);
    /// It as "1:2" or "5:1".
    QString ratioText() const;
    /// @}

    /// Records a gesture made of many unrecorded changes, as one step:
    /// from where the view was when it started.
    void recordFrom(const ViewState &start);
    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }
    void undo();
    void redo();

signals:
    /// It looks elsewhere, or its history changed.
    void changed();

private:
    /// Adds a step to the history, which nothing undone survives.
    void record(const ViewState &from);

    QSizeF size_{1, 1};
    double paper_ = 1;
    ViewState state_;
    std::vector<ViewState> undo_, redo_;
};
