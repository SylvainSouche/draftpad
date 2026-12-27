/// @file Viewer.h
/// The view: a widget that draws the drawing, as the core holds it, through
/// the view port, with what the tool controller is up to. It changes
/// nothing: the mouse and the keys go to the controller.
#pragma once

#include "Core.h"
#include "NotePainter.h"
#include "Styles.h"
#include "ToolController.h"
#include "ViewPort.h"

#include <QPixmap>
#include <QPointF>
#include <QWidget>

#include <optional>
#include <string>
#include <vector>

class QPainter;
class GpuSurface;

/// The view: draws the drawing, and hands the mouse to the tools.
class Viewer : public QWidget {
    Q_OBJECT
public:
    Viewer(Core &core, ViewPort &port, ToolController &tools,
           QWidget *parent = nullptr);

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
    /// @name The drawing on paper (Page.cpp)
    /// @{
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
    /// @}

signals:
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
    using Shapes = std::vector<const Shape *>;

    /// What the drawing is drawn through: the page's, or the view's.
    const ViewPort &port() const { return page_ ? *page_ : port_; }
    const ToolState &now() const { return tools_.state(); }
    /// The unit's size on the screen, for the scale against paper.
    void updatePaperScale();
    /// The note drawn at a place, empty if none.
    std::string noteAt(QPointF screen) const;

    // How things look.
    // @impl 0f87-6b22-5a9a-6a83
    /// A default style, for the screen or the page being printed, its
    /// sizes in the painter's units.
    EntityStyle defaultStyle(Entity e) const;
    /// How a feature looks: its own graphics, else the default's.
    EntityStyle lookOf(const Shape &s) const;
    /// How a constraint or an annotation looks, as it is now.
    EntityStyle noteLook(const Shape &s) const;
    /// The color of a part of the frame: selected, hovered, or red.
    QColor frameColor(const std::string &id) const;
    /// Whether a click, or the tool, takes a feature.
    bool taken(const Shape &s) const;

    // The drawing (Viewer.cpp, WallView.cpp).
    void drawGrid(QPainter &p);
    void paintGrid(QPainter &p);
    void drawHiddenWorld(QPainter &p);
    void drawOrigin(QPainter &p);
    void drawOtherTabs(QPainter &p);
    void drawActiveTab(QPainter &p, const Shapes &order);
    /// Draws a feature, bigger if chosen (selected, or what a click
    /// would take); another tab's (label false) has no names.
    void drawShape(QPainter &p, const Shape &s, const EntityStyle &look,
                   bool chosen = false, bool label = true);
    void drawPointShape(QPainter &p, const Shape &s, const EntityStyle &look,
                        bool chosen, bool label);
    void drawLineShape(QPainter &p, const Shape &s);
    /// A point's marker annotation: a symbol, and a leader to it.
    void drawMarkerNote(QPainter &p, const Shape &s, const QColor &color);
    // @impl 0f87-6b22-88ef-7110
    /// Draws the walls among shapes: their fill, and one outline.
    void drawWalls(QPainter &p, const Shapes &shown);
    // @impl 0f87-6b23-d30e-854b
    /// Draws the doors and windows among shapes, and any opening that is
    /// selected, or has a problem.
    void drawOpenings(QPainter &p, const Shapes &shown);
    /// Draws a constraint or annotation; inputs, when given, stand for
    /// its refs (a preview, which a click does not find).
    void drawNote(QPainter &p, const Shape &s,
                  const Shapes *inputs = nullptr);

    // What the active tool would do (ToolPreview.cpp).
    void drawToolPreview(QPainter &p);
    void drawArcPreview(QPainter &p, QPointF mouse);
    void drawPolylinePreview(QPainter &p, QPointF mouse);
    void drawOpeningPreview(QPainter &p);
    void drawPluginPreview(QPainter &p);
    void drawPreviewNote(QPainter &p);
    void drawSnap(QPainter &p);
    void drawBox(QPainter &p);
    /// Draws an arc given in drawing units: angles in degrees,
    /// counterclockwise.
    void drawWorldArc(QPainter &p, QPointF center, double r, double start,
                      double sweep);

    // Fixed on the screen, over the drawing (Overlay.cpp).
    void drawRulers(QPainter &p);
    void drawAxisOverlay(QPainter &p);
    void drawGuidePreview(QPainter &p);
    /// The coordinate of the guide being dropped or dragged, by it.
    void drawGuideValue(QPainter &p);

    Core &core_;
    ViewPort &port_;
    ToolController &tools_;
    /// Set while a page is drawn.
    const ViewPort *page_ = nullptr;
    GpuSurface *gpu_ = nullptr;
    /// The background and grid, drawn again only when the view, the
    /// size or the settings change: a mouse move only copies it.
    QPixmap gridCache_;
    QString gridKey_;
    /// Where the notes were drawn, for picking them.
    std::vector<NoteHit> noteHits_;
};
