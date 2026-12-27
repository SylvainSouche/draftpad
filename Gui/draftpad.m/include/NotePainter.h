/// @file NotePainter.h
/// Draws one constraint or annotation, as the view and the page show it.
#pragma once

#include "Core.h"
#include "Styles.h"
#include "ViewPort.h"

#include <QFont>
#include <QPointF>
#include <QRectF>
#include <QString>

#include <optional>
#include <string>
#include <utility>
#include <vector>

class QPainter;

/// Where a note was drawn, and which: what a click finds it by.
using NoteHit = std::pair<QRectF, std::string>;

/// Draws a constraint or an annotation from what the core describes of
/// it. Lines and points are in the coordinates of the surface.
class NotePainter {
public:
    /// The features a note is on, a null for the frame's parts.
    using Inputs = std::vector<const Shape *>;

    /// behind is the color put under its labels. The painter keeps its
    /// font.
    NotePainter(QPainter &p, const Core &core, const ViewPort &port,
                const EntityStyle &look, const QColor &behind);
    ~NotePainter();
    NotePainter(const NotePainter &) = delete;
    NotePainter &operator=(const NotePainter &) = delete;

    /// Draws it. Inputs, when given, stand for its refs: a preview, whose
    /// inputs need not be features yet, and which has no value.
    void draw(const Shape &note, const Inputs *inputs = nullptr);
    /// Where its parts were drawn.
    const std::vector<NoteHit> &hits() const { return hits_; }

private:
    using Segment = std::pair<QPointF, QPointF>;

    // One kind of note each.
    void coincident();
    void direction(const QString &letter);
    void relation(const QString &letter);
    void symmetric();
    void curveParameter();
    void fixed();
    void coordinates(QPointF at, QPointF world);
    void distance();
    void axisDistance(bool horizontal);
    void length();
    void radius(const Shape &circle);
    void angle();
    void text();

    // What they are made of.
    /// A label, on a patch of what is behind.
    void label(QPointF at, const QString &text);
    void arrow(QPointF tip, QPointF from);
    /// A dimension between two places, its line through the leader (or a
    /// little off when there is none).
    void dimension(QPointF a, QPointF b, const QString &text);
    /// A letter beside the line or the circle of an input.
    void beside(std::size_t input, const QString &letter);

    /// The input as a point, or as a line by two places: segments, guides
    /// and axes.
    std::optional<QPointF> pointOf(std::size_t input) const;
    std::optional<Segment> lineOf(std::size_t input) const;
    const Shape *input(std::size_t i) const;
    /// A length on the surface, in drawing units.
    double gap(QPointF a, QPointF b) const;
    /// The note's value; for a preview, what is measured on the surface.
    double valueOr(double measured) const;
    /// Where the lines cross (extended); none when parallel.
    static std::optional<QPointF> crossing(const Segment &a,
                                           const Segment &b);

    QPainter &p_;
    const Core &core_;
    const ViewPort &port_;
    const EntityStyle look_;
    const QColor behind_;
    const QFont was_;
    double away_ = 1; ///< Labels are this much further, for a big font.
    // The note being drawn.
    const Shape *note_ = nullptr;
    nlohmann::json props_;
    Inputs in_;
    std::vector<std::string> frames_; ///< "origin", "x-axis"... per input.
    std::optional<QPointF> leader_;
    double value_ = 0;
    bool preview_ = false;
    std::vector<NoteHit> hits_;
};
