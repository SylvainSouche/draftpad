/// @file ToolController.h
/// The controller of the view: turns the mouse and the keys into commands
/// of the core and changes of the view. It draws nothing; what it is up
/// to, for the viewer to draw, is its state().
#pragma once

#include "Core.h"
#include "ViewPort.h"
#include "Walls.h"

#include <QElapsedTimer>
#include <QPointF>
#include <QString>

#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

class QKeyEvent;
class QMouseEvent;
class QWheelEvent;

/// The commands that take mouse input: Select, the geometry, the
/// geometric operations; Plugin is a tool a plugin describes (a
/// constraint or annotation).
enum class Tool {
    Select,
    Point,
    Line,
    Circle,
    Arc,
    Polyline,
    Split,
    Cut,
    Relimit,
    Symmetry,
    Wall,
    Opening,
    Door,
    Window,
    Plugin
};

/// A tool's key: "select", "point", "line"...; "tool" for Plugin.
const char *toolName(Tool tool);
/// The tool of a key; none for an unknown one, or "tool".
std::optional<Tool> toolNamed(const std::string &key);

/// A point input as the active tool would take it at a place of the
/// screen: the snapped place, and what to give the core.
struct ToolInput {
    QPointF at;
    nlohmann::json value;
    Candidate::Kind kind = Candidate::Kind::Free;
    nlohmann::json anchors = nlohmann::json::array();
};

/// A plugin tool's input: what was clicked, as the kind of input its
/// forms name.
struct ToolPick {
    std::string kind;     ///< "point", "line", "circle", ...
    nlohmann::json value; ///< The reference to give.
    QPointF at;
    std::string id;       ///< The feature, when one was clicked.
};

/// An element of the polyline being drawn.
struct PolyElement {
    ToolInput to;
    bool arc = false;
    std::optional<QPointF> direction; ///< A first arc's, dragged.
};

/// What the mouse is doing. PolyDrag: a press dragged while drawing a
/// polyline, which makes the next element an arc. NoteDrag: the leader or
/// the text of a note.
enum class Gesture {
    None, Pan, Zoom, Click, Drag, Ruler, PolyDrag, Box, NoteDrag
};

/// What the controller is up to, as the viewer shows it.
struct ToolState {
    Tool tool = Tool::Select;
    std::vector<ToolInput> inputs;    ///< Those taken so far.
    std::optional<ToolInput> preview; ///< What a click would take.
    std::string hoverId;              ///< The feature it would take.
    QPointF mouse;
    Gesture gesture = Gesture::None;
    QPointF pressAt;            ///< Where the gesture started.
    bool guideVertical = false; ///< Ruler: from the left one.
    // The polyline and the operations.
    std::vector<PolyElement> poly;
    bool polyArcNext = false;
    std::optional<QPointF> polyDirection;
    std::string target, cutter;     ///< What an operation cuts, with what.
    std::vector<QPointF> cuts;      ///< Where a split cuts.
    std::vector<std::string> opIds; ///< What a symmetry copies.
    // The plugin tool.
    std::vector<ToolPick> picked;
    bool placing = false; ///< The last click places the note.
    std::optional<ToolPick> pickPreview;
};

/// Runs the tools.
// @impl 0f87-6b30-e7c2-c61c
class ToolController : public QObject {
    Q_OBJECT
public:
    ToolController(Core &core, ViewPort &port, QObject *parent = nullptr);

    /// @name The active tool
    /// @{
    /// Activates a tool: one-shot, or persistent until Escape.
    void setTool(Tool tool, bool persistent = false);
    /// Activates a plugin's tool, as tools.list describes it.
    void setPluginTool(const nlohmann::json &tool, bool persistent = false);
    Tool tool() const { return now_.tool; }
    bool persistent() const { return persistent_; }
    /// The active tool's key: "select", "point"..., "tool:<name>".
    QString toolKey() const;
    /// The plugin's tool, as described; null when it is not one.
    const nlohmann::json &plugin() const { return plugin_; }
    /// Ends a tool that takes any number of clicks (polyline, split, the
    /// features of a symmetry), as Enter or a double click do.
    void complete();
    const ToolState &state() const { return now_; }
    /// @}

    /// @name What part of the drawing is seen
    /// @{
    /// Shows all of the active tab.
    void showAll();
    /// Shows the selected features.
    void showSelection();
    /// @}

    /// @name What the tools make
    /// @{
    /// Whether Symmetry keeps what it makes symmetric, by a constraint,
    /// or makes a one-shot copy.
    void setKeepSymmetric(bool on) { keepSymmetric_ = on; }
    bool keepSymmetric() const { return keepSymmetric_; }
    // @impl 0f87-6b22-88ef-7110
    /// The width and the side Wall gives the lines it is given.
    void setWall(const walls::Settings &s) { wall_ = s; }
    // @impl 0f87-6b23-d30e-854b
    /// The width of what Opening, Door and Window make, as typed.
    void setOpeningWidth(const QString &width) { openingWidth_ = width; }
    /// The lines and walls among the selected features: what Wall takes.
    std::vector<std::string> selectedForWalls() const;
    /// @}

    /// What a click gives a panel that asks for an input (the deletion
    /// panel): the point input there, and the feature there, if any.
    struct Pick {
        nlohmann::json point;
        std::string feature;
    };
    /// While set, a click goes to it instead of the active tool.
    std::function<void(const Pick &)> picker;
    /// Asks the text of a text annotation; nothing when cancelled.
    std::function<std::optional<QString>()> askText;
    /// The note drawn at a place, empty if none: the viewer knows.
    std::function<std::string(QPointF)> noteAt;

    /// @name The mouse and the keys, from the viewer
    /// @{
    void mousePress(const QMouseEvent &e);
    void mouseMove(const QMouseEvent &e);
    void mouseRelease(const QMouseEvent &e);
    /// Whether the double click was the tool's.
    bool mouseDoubleClick(const QMouseEvent &e);
    /// A right click: whether it was the tool's.
    bool contextClick();
    void wheel(const QWheelEvent &e);
    /// Whether the key was the tool's.
    bool keyPress(const QKeyEvent &e);
    bool keyRelease(const QKeyEvent &e);
    /// @}

    /// @name What is at a place of the screen
    /// @{
    /// What a click selects: a note first, then the frame, then the
    /// nearest geometry.
    std::string featureAt(QPointF screen);
    /// The frame, on the origin reference or the axis overlay:
    /// "frame:origin", "frame:x-axis", "frame:y-axis" or empty.
    std::string frameAt(QPointF screen) const;
    /// Where a leader goes: snapped with shift.
    QPointF leaderAt(QPointF screen) const;
    /// @}

    /// @name What the active tool would do, for the viewer to preview
    /// @{
    /// Whether the tool takes its inputs as features, not places.
    bool picksFeatures() const;
    /// The form of the plugin's tool its inputs fill, or null.
    const nlohmann::json *exactForm() const;
    // @impl 0f87-6b23-d30e-854b
    /// The kind of opening the tool makes; empty for another tool.
    std::string openingKind() const;
    /// What it would ask of geometry.opening where the mouse is: null
    /// off the walls.
    nlohmann::json openingAsked() const;
    /// The guide being dropped or dragged: whether vertical, its place.
    std::optional<std::pair<bool, double>> movingGuide() const;
    /// Its coordinate, as shown beside it ("x = 12.5 mm"); or empty.
    QString guideValueText() const;
    /// @}

signals:
    void toolChanged();
    /// Escape was pressed: what waits for a click may give up.
    void escaped();
    /// Something the viewer shows changed.
    void changed();
    /// What is under the mouse, for the status bar.
    void hovered(const QString &what);
    /// Where the mouse is, in drawing units.
    void moved(QPointF world);
    /// What the active tool waits for, for the status bar.
    void prompt(const QString &text);
    void cursorChanged(Qt::CursorShape shape);

private:
    // The tools (ToolController.cpp).
    /// Takes the selection as the tool's first inputs.
    void consumeSelection();
    void consumeForPlugin();
    void consumePoints();
    void click(QPointF screen, Qt::KeyboardModifiers mods);
    void clickPoint(const ToolInput &in);
    void clickLine(const ToolInput &in);
    void clickCircle(const ToolInput &in);
    /// Ends a tool, or readies it for the next one if persistent.
    void finish();
    /// Forgets the inputs taken.
    void forget();
    void restoreCursor();
    void updatePrompt();
    QString promptText() const;
    QString pluginPrompt() const;

    // The gestures (ToolGestures.cpp).
    void startDrag();
    /// @name A view gesture: one pan button down, the other zooms
    /// @{
    bool viewGesture() const;
    void startPan(QPointF at);
    void endPan();
    /// @}
    /// Ends a drag of features or of a note.
    void endDrag();
    /// Shift went down or up: what a click would take changes.
    void setShift(bool down);
    void hover();
    /// The feature a click where the mouse is would take.
    std::string hoveredFeature();
    QString hoveredName() const;
    /// Moves what a drag takes, from where it began to a place.
    void dragTo(QPointF screen, bool snapped);
    void dragNote(QPointF screen, bool snapped);
    void dropGuide();
    /// Box selection: to the right what is wholly inside, to the left
    /// what the box touches.
    void selectBox(QPointF from, QPointF to, bool add);

    // What is at a place (Picking.cpp).
    /// Works out what is under a place (hover decoding).
    void look(QPointF screen);
    ToolInput inputAt(QPointF screen, bool quantize);
    /// A quantized place, from the core.
    std::optional<QPointF> snap(const nlohmann::json &params) const;
    void select(QPointF screen, bool toggle);
    /// A line, circle or arc of the active tab.
    std::string curveAt(QPointF screen);
    /// A point, line, circle or arc, of any tab.
    std::string cutterAt(QPointF screen);
    /// The line, or the wall, that Wall would take.
    std::string wallLineAt(QPointF screen);
    /// A door by its leaf or its arc, which are out of the wall.
    std::string doorAt(QPointF screen) const;
    std::string axisAt(QPointF screen) const;

    // The arc, the polyline and the operations (GeometryTools.cpp).
    void clickArc(const ToolInput &in);
    void clickPolyline(const ToolInput &in, bool drag, QPointF direction);
    /// Makes the polyline drawn so far, closed or not.
    void runPolyline(bool close);
    void clickOperation(QPointF screen);
    void clickWall(QPointF screen);
    void clickOpening(QPointF screen);
    /// What geometry.opening would be asked at a place: null off the
    /// walls. flip hinges a door at its other side.
    nlohmann::json openingAt(QPointF screen, bool flip) const;
    void clickSplit(QPointF screen);
    /// Cut and Relimit.
    void clickCut(QPointF screen);
    void clickSymmetry(QPointF screen);
    void runSplit();
    void runSymmetry(const nlohmann::json &about);
    void makeWalls(const std::vector<std::string> &ids);

    // The plugins' tools (PluginTools.cpp).
    std::optional<ToolPick> pick(QPointF screen);
    const nlohmann::json &forms() const;
    std::vector<std::string> nextKinds() const;
    void clickPlugin(QPointF screen);
    void makePlugin(std::optional<QPointF> at);

    Core &core_;
    ViewPort &port_;
    ToolState now_;
    bool persistent_ = false;
    Under under_; ///< What is under the mouse.
    bool space_ = false, shift_ = false;

    // The gesture under way.
    /// A view gesture: the button that started it and ends it (middle, or
    /// left with space), the view it started from, and the one its
    /// present stretch of panning started from.
    Qt::MouseButton panButton_ = Qt::NoButton;
    ViewState gestureStart_, panStart_;
    QPointF zoomAnchor_;
    QElapsedTimer wheelTimer_;
    std::vector<std::string> dragIds_; ///< What a drag moves.
    /// The guide a drag took, its place when taken; empty otherwise.
    std::string guideId_;
    double guideFrom_ = 0;
    bool dragRecorded_ = false; ///< The drag's last move is an undo step.
    /// NoteDrag: the note, which of its props holds the place ("leader"
    /// or "position"), and where it was.
    std::string noteId_, noteKey_;
    QPointF noteFrom_;

    bool opIdsDone_ = false;
    bool keepSymmetric_ = false;
    walls::Settings wall_{"200 mm", "center"};
    QString openingWidth_ = "900 mm";
    nlohmann::json plugin_;
};
