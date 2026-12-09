/// @file Viewer.h
/// The 2D viewer: draws the drawing, pans and zooms, and runs the
/// creation commands' mouse input.
#pragma once

#include "Core.h"

#include <QElapsedTimer>
#include <QPointF>
#include <QWidget>

#include <functional>
#include <optional>
#include <string>
#include <utility>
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
    static constexpr double kRuler = 20; ///< a ruler's width, in pixels
    /// The commands that take mouse input; Plugin is a tool a plugin
    /// describes (a constraint or annotation).
    enum class Tool { Select, Point, Line, Circle, Plugin };

    explicit Viewer(Core &core, QWidget *parent = nullptr);

    /// Activates a command: one-shot, or persistent until Escape.
    void setTool(Tool tool, bool persistent = false);
    /// Activates a plugin's tool, as tools.list describes it.
    void setPluginTool(const nlohmann::json &tool, bool persistent = false);
    Tool tool() const { return tool_; }
    /// The active command, as "point", "line", "circle", "tool:<name>",
    /// or empty for Select.
    QString toolKey() const;
    /// Asks the text of a text annotation; nothing when cancelled.
    std::function<std::optional<QString>()> askText;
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
    /// A context menu was asked for on a feature.
    void contextMenuAsked(const std::string &id, QPoint global);

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void wheelEvent(QWheelEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void keyReleaseEvent(QKeyEvent *) override;
    void contextMenuEvent(QContextMenuEvent *) override;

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

    // A plugin tool's inputs: what was clicked, as the kind of input
    // its forms name.
    struct Picked {
        std::string kind;     ///< "point", "line", "circle", ...
        nlohmann::json value; ///< The reference to give.
        QPointF at;
        std::string id;       ///< The feature, when one was clicked.
    };
    std::optional<Picked> pick(QPointF screen);
    const nlohmann::json &forms() const;
    std::vector<std::string> nextKinds() const;
    const nlohmann::json *exactForm() const;
    void clickPlugin(QPointF screen);
    void makePlugin(std::optional<QPointF> at);
    /// The feature under a screen position: a note first, then the
    /// nearest geometry.
    std::string featureAt(QPointF screen);
    /// Draws a constraint or annotation; inputs, when given, stand for
    /// its refs (a preview, whose inputs need not be features yet).
    void drawNote(QPainter &p, const Shape &s,
                  const std::vector<const Shape *> *inputs = nullptr);
    void drawPreviewNote(QPainter &p);
    /// Where a leader goes for a mouse position: snapped with shift.
    QPointF leaderAt(QPointF screen);
    QColor noteColor(const Shape &s) const;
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
    enum class Gesture { None, Pan, Zoom, Click, Drag, Ruler } gesture_ =
        Gesture::None;
    // Rulers and the axis overlay (Overlay.cpp).
    bool inRuler(QPointF screen) const;
    void drawRulers(QPainter &p);
    void drawAxisOverlay(QPainter &p);
    void drawGuidePreview(QPainter &p);
    /// The axis of the overlay under a screen position: "x-axis",
    /// "y-axis" or empty.
    std::string axisAt(QPointF screen) const;
    bool guideVertical_ = false; ///< a guide dragged from the left ruler
    /// The frame under a screen position, on the origin reference or
    /// the overlay: "frame:origin", "frame:x-axis", "frame:y-axis" or
    /// empty.
    std::string frameAt(QPointF screen) const;
    /// The color of a part of the frame: selected, hovered, or red.
    QColor frameColor(const std::string &id) const;
    std::vector<std::string> dragIds_; ///< what a drag moves
    bool dragRecorded_ = false; ///< the drag's last move is an undo step
    void dragTo(QPointF screen);
    QPointF pressAt_, zoomAnchor_;
    ViewState gestureStart_;
    QElapsedTimer wheelTimer_;
    nlohmann::json plugin_;
    std::vector<Picked> picked_;
    bool placing_ = false; ///< the last click places the note
    std::optional<Picked> pickPreview_;
    std::string hoverId_; ///< the feature a click would take
    std::vector<std::pair<QRectF, std::string>> noteHits_;
};
