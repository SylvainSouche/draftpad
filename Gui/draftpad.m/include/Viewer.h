/// @file Viewer.h
/// The 2D viewer: draws the drawing, pans and zooms, and runs the
/// creation commands' mouse input.
#pragma once

#include "Core.h"

#include <QElapsedTimer>
#include <QPointF>
#include <QWidget>

#include <optional>
#include <vector>

class QPainter;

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

class Viewer : public QWidget {
    Q_OBJECT
public:
    /// The commands that take mouse input. Select does nothing yet.
    enum class Tool { Select, Point, Line, Circle };

    explicit Viewer(Core &core, QWidget *parent = nullptr);

    /// Activates a command: one-shot, or persistent until Escape.
    void setTool(Tool tool, bool persistent = false);
    Tool tool() const { return tool_; }
    bool persistent() const { return persistent_; }

    QPointF toWorld(QPointF screen) const;
    QPointF toScreen(QPointF world) const;
    ViewState view() const { return view_; }
    /// Changes the view; recorded in the view's own history unless not.
    void setView(const ViewState &v, bool record = true);
    /// Zooms by a factor about a screen point, which stays put.
    void zoomAt(QPointF screen, double factor, bool record = true);
    /// Shows the whole drawing.
    void reframe();
    /// Shows the selected features.
    void zoomOnSelection();
    bool canUndoView() const { return !undo_.empty(); }
    bool canRedoView() const { return !redo_.empty(); }
    void undoView();
    void redoView();
    /// The scale of the view against paper, as "1:2" or "5:1".
    QString scaleText() const;

signals:
    void toolChanged();
    void viewChanged();
    /// What is under the mouse, for the status bar.
    void hovered(const QString &what);
    /// Where the mouse is, in drawing units.
    void moved(QPointF world);
    /// What the active command waits for, for the status bar.
    void prompt(const QString &text);

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void wheelEvent(QWheelEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void keyReleaseEvent(QKeyEvent *) override;

private:
    /// A point input as the active command would take it at a screen
    /// position: the snapped place, and what to give the core.
    struct Input {
        QPointF at;
        nlohmann::json value;
        Candidate::Kind kind = Candidate::Kind::Free;
        nlohmann::json anchors = nlohmann::json::array();
    };
    /// Works out what is under a screen position (hover decoding).
    void look(QPointF screen);
    Input inputAt(QPointF screen, bool quantize);
    void click(QPointF screen, Qt::KeyboardModifiers mods);
    void select(QPointF screen, bool toggle);
    /// Takes the selected points as the command's first inputs.
    void consumeSelection();
    bool fit(const std::vector<const Shape *> &shapes);
    void finish();
    void recordView();
    void updatePrompt();
    void drawGrid(QPainter &p);
    void drawShape(QPainter &p, const Shape &s, const QColor &color,
                   double thick);

    Core &core_;
    ViewState view_;
    std::vector<ViewState> undo_, redo_;
    Tool tool_ = Tool::Select;
    bool persistent_ = false;
    std::vector<Input> inputs_;
    std::optional<Input> preview_;
    Under under_; ///< What is under the mouse.
    QPointF mouse_;
    bool space_ = false, shift_ = false;
    enum class Gesture { None, Pan, Zoom, Click } gesture_ = Gesture::None;
    QPointF pressAt_, zoomAnchor_;
    ViewState gestureStart_;
    QElapsedTimer wheelTimer_;
};
