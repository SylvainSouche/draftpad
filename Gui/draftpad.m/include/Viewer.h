/// @file Viewer.h
/// The 2D viewer: draws the drawing, pans and zooms, and runs the
/// creation commands' mouse input.
#pragma once

#include "Core.h"
#include "Styles.h"
#include "Walls.h"

#include <QElapsedTimer>
#include <QPixmap>
#include <QPointF>
#include <QWidget>

#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

class QPainter;
class GpuSurface;

/// Where the view looks: the drawing point at its center, and pixels
/// per drawing unit.
// @impl 0f87-6b1c-26e7-7408
/// Drawing a feature's graphics, in the view and in the editor's lists.
namespace graphics {

/// The pen pattern of a line setting ("dash"...); solid by default.
Qt::PenStyle penStyle(const QString &line);

/// Draws a point symbol ("cross", "plus", "dot", "big-dot", "circle",
/// "square") of a size, centered at c, its strokes width wide.
void drawPoint(QPainter &p, QPointF c, const QString &symbol, double size,
               const QColor &color, double width);

} // namespace graphics

/// The box of shapes, in drawing units: points, segments, circles and
/// arcs; none when there is nothing to frame.
std::optional<QRectF> shapesExtent(const std::vector<const Shape *> &shapes);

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
    /// The length of the origin reference's arms, in pixels.
    static constexpr double kOriginArm = 40;
    /// How near a click takes a feature, in pixels.
    static constexpr double kPick = 8;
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

    explicit Viewer(Core &core, QWidget *parent = nullptr);

    /// Activates a command: one-shot, or persistent until Escape.
    void setTool(Tool tool, bool persistent = false);
    /// Activates a plugin's tool, as tools.list describes it.
    void setPluginTool(const nlohmann::json &tool, bool persistent = false);
    Tool tool() const { return tool_; }
    /// The active command, as "select", "point", "line", "circle" or
    /// "tool:<name>".
    QString toolKey() const;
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
    /// Ends a command that takes any number of clicks (polyline, split,
    /// the features of a symmetry), as Enter or a double click do.
    void complete();
    /// What a click gives a panel that asks for an input (the deletion
    /// panel): the point input there, and the feature there, if any.
    struct Pick {
        nlohmann::json point;
        std::string feature;
    };
    /// While set, a click goes to it instead of the active command.
    std::function<void(const Pick &)> picker;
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
    /// The coordinate of the guide being dropped from a ruler or
    /// dragged, as shown beside it ("x = 12.5 mm"); empty otherwise.
    QString guideValueText();
    /// The scale as a ratio of the view to the real size, and set as
    /// one, about the view's center.
    double scaleRatio() const;
    void setScaleRatio(double ratio);
    /// Pixels per drawing unit at 1:1.
    double paperScale() const;

    /// What draws the view: the CPU (QPainter's raster engine, the
    /// default) or the GPU (QPainter's OpenGL engine). The GPU is taken
    /// only where OpenGL is there; setRenderer says which is in use.
    enum class Renderer { Cpu, Gpu };
    Renderer setRenderer(Renderer r);
    Renderer renderer() const { return gpu_ ? Renderer::Gpu : Renderer::Cpu; }
    /// Asks for a repaint, on whichever renderer is in use. (It hides
    /// QWidget::update, so every repaint the viewer asks goes there.)
    void update();
    /// Draws the whole view: either renderer calls it.
    void paintView(QPainter &p);
    // @impl 0f87-6b20-2726-41f3
    /// Draws the active tab's drawing on a page in points (the painter
    /// set so that a unit is a point), black on white, without the
    /// screen's aids (grid, rulers, frame, guides, constraints,
    /// selection): fitted to the page, or at a scale (paper to real
    /// size) centered on the drawing. Constraints are drawn, black, as
    /// annotations, when asked.
    void paintPage(QPainter &p, QSizeF page, std::optional<double> ratio,
                   bool constraints = false);
    /// The box of the active tab's drawing as shown, in drawing units,
    /// with the leaders of its annotations (and of its constraints, if
    /// asked); none when there is nothing.
    std::optional<QRectF> drawingExtent(bool constraints = false) const;
    /// Points per drawing unit on paper at 1:1.
    double pointsPerUnit() const;

signals:
    void toolChanged();
    /// Escape was pressed: what waits for a click may give up.
    void escaped();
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
    void resizeEvent(QResizeEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void mouseDoubleClickEvent(QMouseEvent *) override;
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
    /// A plugin tool's input: what was clicked, as the kind of input its
    /// forms name.
    struct Picked {
        std::string kind;     ///< "point", "line", "circle", ...
        nlohmann::json value; ///< The reference to give.
        QPointF at;
        std::string id;       ///< The feature, when one was clicked.
    };
    /// PolyDrag: a press dragged while drawing a polyline, which makes
    /// the next element an arc.
    enum class Gesture { None, Pan, Zoom, Click, Drag, Ruler, PolyDrag, Box,
                         NoteDrag };
    /// An element of the polyline being drawn.
    struct PolyElement {
        Input to;
        bool arc = false;
        std::optional<QPointF> direction; ///< a first arc's, dragged
    };

    // The view and the commands (Viewer.cpp).
    /// Works out what is under a screen position (hover decoding).
    void look(QPointF screen);
    Input inputAt(QPointF screen, bool quantize);
    void click(QPointF screen, Qt::KeyboardModifiers mods);
    void select(QPointF screen, bool toggle);
    /// Takes the selection as the command's first inputs.
    void consumeSelection();
    /// Ends a command, or readies it for the next one if persistent.
    void finish();
    /// Moves what a drag takes, from where it began to a screen point.
    void dragTo(QPointF screen, bool snap = false);
    bool fit(const std::vector<const Shape *> &shapes);
    /// The size drawn on: the page being printed, else the widget.
    QSizeF area() const;
    /// Set while a page is drawn (paintPage): its size, in points.
    std::optional<QSizeF> page_;
    void recordView();
    void restoreCursor();
    void updatePrompt();
    void drawGrid(QPainter &p);
    /// The background and grid, drawn again only when the view, the
    /// size or the settings change: a mouse move only copies it.
    GpuSurface *gpu_ = nullptr;
    QPixmap gridCache_;
    void paintGrid(QPainter &p);
    QString gridKey_;
    // @impl 0f87-6b22-5a9a-6a83
    /// A default style, for the screen or the page being printed, its
    /// sizes in the painter's units.
    EntityStyle defaultStyle(Entity e) const;
    /// How a feature looks: its own graphics, else the default's.
    EntityStyle lookOf(const Shape &s) const;
    /// Draws a feature, bigger if chosen (selected, or what a click
    /// would take); another tab's (label false) has no names.
    void drawShape(QPainter &p, const Shape &s, const EntityStyle &look,
                   bool chosen = false, bool label = true);

    // The arc, the polyline and the operations (GeometryTools.cpp).
    void clickArc(const Input &in);
    void clickPolyline(const Input &in, bool drag, QPointF direction);
    /// Makes the polyline drawn so far, closed or not.
    void runPolyline(bool close);
    /// Forgets the inputs the geometry tools and operations took.
    void resetOperation();
    void clickOperation(QPointF screen);
    // @impl 0f87-6b22-88ef-7110
    /// Makes walls of lines, or changes those they have (Walls.cpp).
    void makeWalls(const std::vector<std::string> &ids);
    /// The line, or the wall, that Wall would take at a screen position.
    std::string wallLineAt(QPointF screen);
    /// Draws the walls among shapes: their fill, and one outline.
    void drawWalls(QPainter &p, const std::vector<const Shape *> &shown);
    walls::Settings wall_{"200 mm", "center"};
    // @impl 0f87-6b23-d30e-854b
    /// Draws the doors and windows among shapes, and any opening that is
    /// selected, or has a problem.
    void drawOpenings(QPainter &p, const std::vector<const Shape *> &shown);
    /// The kind of opening the tool makes; empty for another tool.
    std::string openingKind() const;
    /// What the tool would ask of geometry.opening at a screen position:
    /// null off the walls. flip hinges a door at its other side.
    nlohmann::json openingAsked(QPointF screen, bool flip);
    void drawOpeningPreview(QPainter &p);
    QString openingWidth_ = "900 mm";
    /// A line, circle or arc of the active tab under a screen position.
    std::string curveAt(QPointF screen);
    /// A point, line, circle or arc under a screen position, of any tab.
    std::string cutterAt(QPointF screen);
    /// Whether the tool takes its inputs as features, not places.
    bool picksFeatures() const;
    void drawToolPreview(QPainter &p);
    /// Draws an arc given in drawing units: angles in degrees,
    /// counterclockwise.
    void drawWorldArc(QPainter &p, QPointF center, double r, double start,
                      double sweep);

    // The plugin tools and their notes (Notes.cpp).
    std::optional<Picked> pick(QPointF screen);
    const nlohmann::json &forms() const;
    std::vector<std::string> nextKinds() const;
    const nlohmann::json *exactForm() const;
    void clickPlugin(QPointF screen);
    void makePlugin(std::optional<QPointF> at);
    /// Where a leader goes for a mouse position: snapped with shift.
    QPointF leaderAt(QPointF screen);
    /// The feature under a screen position: a note first, then the
    /// frame, then the nearest geometry.
    std::string featureAt(QPointF screen);
    /// How a constraint or an annotation looks, as it is now.
    EntityStyle noteLook(const Shape &s) const;
    /// Draws a constraint or annotation; inputs, when given, stand for
    /// its refs (a preview, whose inputs need not be features yet).
    void drawNote(QPainter &p, const Shape &s,
                  const std::vector<const Shape *> *inputs = nullptr);
    void drawPreviewNote(QPainter &p);

    // The rulers, the frame and the axis overlay (Overlay.cpp).
    bool inRuler(QPointF screen) const;
    /// The frame under a screen position, on the origin reference or
    /// the overlay: "frame:origin", "frame:x-axis", "frame:y-axis" or
    /// empty.
    std::string frameAt(QPointF screen) const;
    /// The axis of the overlay under a screen position: "x-axis",
    /// "y-axis" or empty.
    std::string axisAt(QPointF screen) const;
    /// The color of a part of the frame: selected, hovered, or red.
    QColor frameColor(const std::string &id) const;
    void drawRulers(QPainter &p);
    void drawAxisOverlay(QPainter &p);
    void drawGuidePreview(QPainter &p);
    /// The coordinate of the guide being dropped or dragged, by it.
    void drawGuideValue(QPainter &p);
    std::optional<std::pair<bool, double>> movingGuide();
    /// Box selection: the rectangle being dragged, and what it takes.
    void drawBox(QPainter &p);
    void selectBox(QPointF from, QPointF to, bool add);
    /// NoteDrag: the note whose leader or text moves, which of its props
    /// holds the place ("leader" or "position"), and where it was.
    std::string noteId_, noteKey_;
    QPointF noteFrom_;
    void dragNote(QPointF screen, bool snap);

    Core &core_;
    ViewState view_;
    std::vector<ViewState> undo_, redo_;
    Tool tool_ = Tool::Select;
    bool persistent_ = false;
    std::vector<Input> inputs_;
    std::optional<Input> preview_;
    Under under_; ///< What is under the mouse.
    std::string hoverId_; ///< the feature a click would take
    QPointF mouse_;
    bool space_ = false, shift_ = false;

    // The mouse gesture under way.
    Gesture gesture_ = Gesture::None;
    QPointF pressAt_, zoomAnchor_;
    ViewState gestureStart_;
    // A view gesture (Pan or Zoom): the button that started it and ends it
    // (middle, or left with space), and the view a stretch of panning
    // starts from (gestureStart_ is where the whole gesture started).
    Qt::MouseButton panButton_ = Qt::NoButton;
    ViewState panStart_;
    QElapsedTimer wheelTimer_;
    bool guideVertical_ = false; ///< a guide dragged from the left ruler
    std::vector<std::string> dragIds_; ///< what a drag moves
    /// The guide a drag took, its place when taken; empty otherwise.
    std::string guideId_;
    double guideFrom_ = 0;
    bool dragRecorded_ = false; ///< the drag's last move is an undo step

    // The geometry tools and the operations.
    std::vector<PolyElement> poly_;
    bool polyArcNext_ = false;
    std::optional<QPointF> polyDirection_;
    std::string target_, cutter_; ///< what an operation cuts, and with
    std::vector<QPointF> at_;     ///< where a split cuts
    std::vector<std::string> opIds_; ///< what a symmetry copies
    bool opIdsDone_ = false;
    bool keepSymmetric_ = false;

    // The plugin tool.
    nlohmann::json plugin_;
    std::vector<Picked> picked_;
    bool placing_ = false; ///< the last click places the note
    std::optional<Picked> pickPreview_;
    /// Where the notes were drawn, for picking them.
    std::vector<std::pair<QRectF, std::string>> noteHits_;
};
