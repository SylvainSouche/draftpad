/// @file Core.h
/// The GUI's link to the core: a session in the same process, driven
/// through the command API, and what it holds, as the GUI draws it.
#pragma once

#include <nlohmann/json.hpp>

#include <QColor>
#include <QObject>
#include <QPointF>
#include <QPolygonF>
#include <QString>

#include <cstdint>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace dp {
class LocalServer;
class Command;
class Registry;
class Session;
} // namespace dp

class QTimer;

/// A feature as the GUI draws it, taken from what the core describes.
struct Shape {
    enum class Kind { Point, Line, Circle, Arc, Guide, Other };
    Kind kind = Kind::Other;
    std::string id;
    QString name, type, role;
    bool anonymous = false;
    bool construction = false;
    bool active = true;
    bool hidden = false; ///< In the hidden world.
    QPointF a, b;        ///< A point; a line's ends; a circle's center.
    double radius = 0;   ///< Circle and arc.
    double start = 0;    ///< Arc: start angle, degrees.
    double sweep = 0;    ///< Arc: counterclockwise sweep, degrees.
    bool infinite = false;
    bool vertical = false; ///< Guide.
    double position = 0;   ///< Guide: x of a vertical one, y otherwise.
    // @impl 0f87-6b22-88ef-7110
    /// What a wall covers, between its openings, or an opening: polygons,
    /// counterclockwise; none for the rest.
    std::vector<QPolygonF> areas;
    bool face = false;  ///< A line that is a part of a wall or opening.
    std::string owner;  ///< What it is a part of: a wall or an opening.
    QString problem;    ///< Why it cannot be as it is, if it cannot.
    bool axis = false;  ///< A line that a wall is on.
    std::string layer;     ///< The layer it is on; none for the frame.
    std::string tab;       ///< The tab of that layer.
    nlohmann::json data;   ///< The core's description.
    // @impl 0f87-6b1c-26e7-7408
    /// Its own graphics, from its style; what is unset takes the
    /// default.
    struct Graphics {
        QColor color;     ///< Invalid: the default.
        QString line;     ///< "dash", "dot"...; empty: the default.
        double width = 0; ///< Screen pixels; 0: the default.
        QString point;    ///< "cross", "big-dot"...; empty: the default.
        double size = 0;  ///< Screen pixels; 0: the default.
        // @impl 0f87-6b1c-3f2d-be22
        std::string marker; ///< The symbol of a point drawn as "svg".
        /// A point's marker annotation: a symbol at an offset.
        struct Annotation {
            std::string symbol; ///< Empty: none.
            QPointF offset;     ///< x right, y up.
            bool drawingUnit = false; ///< Offset and size: else pixels.
            double size = 24;   ///< Its height.
            bool leader = false; ///< A line from the point to it.
        } annotation;
    } graphics;

    bool isWall() const { return type == "wall"; }
    bool isOpening() const { return type == "opening"; }
    /// One of its properties, if a text: "side", "kind"...
    std::string prop(const char *key) const;
    /// A place among its properties, such as "leader"; none if it is not
    /// [x, y]. The core takes any value: a script may have set it.
    std::optional<QPointF> placeProp(const char *key) const;
    /// What the user calls it: its name, or else its type.
    QString label() const { return name.isEmpty() ? type : name; }
    /// The kinds of input it can be for a tool, as the tools' forms
    /// name them: "point", "line", "circle", "curve", "feature".
    /// Constraints and annotations are none.
    std::vector<std::string> inputKinds() const;
};

/// A layer of a tab, as tab.list describes it.
struct LayerInfo {
    std::string id;
    QString name;
    bool visible = true;
    bool current = false; ///< The one new features go on, in its tab.
};

/// A tab of the drawing, with its layers top first.
struct TabInfo {
    std::string id;
    QString name;
    bool active = false;
    std::vector<LayerInfo> layers;
};

/// What a point input can be at a place, as input.candidates gives it.
struct Candidate {
    enum class Kind { Point, Vertex, Intersection, On, Free };
    Kind kind = Kind::Free;
    int dof = 2;
    QPointF at;
    nlohmann::json input;   ///< To give a command as a point input.
    nlohmann::json anchors; ///< To make a named point there.
    QString label;
};

/// What is under a place: the candidates, fewest degrees of freedom
/// first, and the features, nearest first.
struct Under {
    std::vector<Candidate> candidates;
    std::vector<std::string> features;
};

/// Owns the registry and session; runs commands and keeps the shapes.
class Core : public QObject {
    Q_OBJECT
public:
    explicit Core(QObject *parent = nullptr);
    ~Core() override;

    /// Loads the plugins of a directory; returns how many loaded.
    int loadPlugins(const QString &dir);

    /// Runs a command. On failure, emits failed() and returns nothing.
    std::optional<nlohmann::json>
    run(const std::string &command,
        const nlohmann::json &params = nlohmann::json::object());

    /// Adds a command of this GUI to those that scripts and agents have.
    void addCommand(std::unique_ptr<dp::Command> command);

    /// Shows what other clients changed, if they did.
    void sync();

    /// The features, in creation order.
    const std::vector<Shape> &shapes() const { return shapes_; }

    /// The tabs, in their order, each with its layers top first.
    const std::vector<TabInfo> &tabs() const { return tabs_; }
    /// The active tab.
    const TabInfo &activeTab() const;
    /// The current layer of the active tab.
    const LayerInfo &currentLayer() const;
    /// The tab and the layer of a layer id, or null.
    const TabInfo *tabOfLayer(const std::string &layer) const;
    const LayerInfo *layer(const std::string &id) const;
    /// Whether a feature is on the active tab (the frame is on all).
    bool onActiveTab(const Shape &s) const;
    // @impl 0f87-6b1a-a49c-c727
    /// What the view shows: the shown world or the hidden one; hidden
    /// layers or not; other tabs' geometry or not. A state of this GUI,
    /// not of the drawing.
    struct Showing {
        bool hidden = false;
        bool allLayers = false;
        bool otherTabs = true;
        bool operator==(const Showing &) const = default;
    };
    const Showing &showing() const { return showing_; }
    void setShowing(const Showing &s);
    /// Whether a feature is in the world shown and on a layer shown
    /// (the frame always is); another tab's, see showing().otherTabs.
    bool shown(const Shape &s) const;
    /// Where a feature's layer is in its tab's list, 0 the top one;
    /// what is drawn last is on top.
    int layerRank(const Shape &s) const;
    /// The fixed frame, selectable like features: the point Origin
    /// ("frame:origin") and the X and Y axes ("frame:x-axis",
    /// "frame:y-axis"). They are not in shapes().
    const std::vector<Shape> &frames() const { return frames_; }
    static bool isFrame(const std::string &id)
    {
        return id.rfind("frame:", 0) == 0;
    }
    /// What the core is given for a selected id: the id, or for the
    /// frame {"frame": "origin"}.
    static nlohmann::json refOf(const std::string &id);
    /// The selection without the frame, for what edits features.
    std::vector<std::string> selectedFeatures() const;
    /// Whether every feature linked to this one through constraints is
    /// fully constrained (the group has no degree of freedom left).
    bool groupFull(const std::string &id) const
    {
        return fullGroup_.count(id) > 0;
    }
    /// The shape of an id, or null.
    const Shape *shape(const std::string &id) const;
    /// What is under a place, within a tolerance in drawing units.
    Under under(QPointF at, double tolerance);
    // @impl 0f87-6b23-d30e-854b
    /// Where geometry.opening would make an opening (see
    /// geometry.openingAt); none when it is not asked of a wall.
    std::optional<nlohmann::json>
    openingAt(const nlohmann::json &params) const;

    /// The selection set, in the order things were selected: a state of
    /// this GUI, not of the drawing.
    const std::vector<std::string> &selection() const { return selection_; }
    void setSelection(std::vector<std::string> ids);
    bool selected(const std::string &id) const;

    /// Whether a constraint is one the last solve could not satisfy.
    bool overConstrained(const std::string &id) const
    {
        return over_.count(id) > 0;
    }
    /// The number of changes made to the drawing so far.
    std::uint64_t version() const { return version_; }
    /// How many constraints the last solve could not satisfy.
    std::size_t overCount() const { return over_.size(); }
    /// The SVG of a symbol, the drawing's own copy or a library's; null
    /// when there is none.
    const std::string *symbolSource(const std::string &key);
    /// The tools of the plugins (tools.list).
    const std::vector<nlohmann::json> &tools();

    /// The code and data of the last command that failed.
    const std::string &lastErrorCode() const { return errorCode_; }
    const nlohmann::json &lastErrorData() const { return errorData_; }

    QString unit() const { return unit_; }
    /// The drawing's length unit, in millimeters.
    double mmPerUnit() const;
    /// The active tab's features as shown, the bottom layer first: the
    /// order they are drawn in.
    std::vector<const Shape *> drawingOrder() const;
    QString path() const { return path_; }
    bool canUndo() const { return canUndo_; }
    bool canRedo() const { return canRedo_; }
    /// Whether the drawing changed since it was opened or saved.
    bool modified() const;

    /// The session, for what is about sessions: leases, tests. The GUI
    /// acts on the drawing through run().
    dp::Session &session() { return *session_; }

    /// Serves the session to scripts and agents on a local socket that
    /// only the user's account can open (a path, or the default one);
    /// returns its path, empty when it could not be opened (the reason
    /// goes to failed()).
    QString serve(const QString &path = QString());
    /// The socket's path, empty when not serving.
    QString socketPath() const;
    /// Holds the socket's requests back, during a drag: its moves undo
    /// one another, and nothing else may come in between.
    void holdRequests(bool hold) { holding_ = hold; }

signals:
    /// The drawing changed: shapes, unit, file or undo state.
    void changed();
    /// A command failed; the message is for the user.
    void failed(const QString &message);
    void selectionChanged();

private:
    void refresh();
    /// Finds the groups of features linked through constraints.
    void findGroups();

    std::unique_ptr<dp::Registry> registry_;
    std::unique_ptr<dp::Session> session_;
    std::unique_ptr<dp::LocalServer> server_;
    QTimer *serving_ = nullptr;
    bool holding_ = false;
    /// What the GUI shows of the session's view state: the active tab
    /// and its current layer, which change no version.
    std::pair<std::uint64_t, std::uint64_t> viewState_;
    std::vector<Shape> shapes_, frames_;
    std::unordered_map<std::string, std::size_t> places_; ///< In shapes_.
    std::vector<TabInfo> tabs_;
    std::set<std::string> fullGroup_; ///< in a group with no freedom
    std::vector<std::string> selection_;
    Showing showing_;
    std::set<std::string> over_;
    std::optional<std::vector<nlohmann::json>> tools_;
    /// What symbol.get gave since the drawing or the libraries changed.
    std::map<std::string, std::optional<std::string>> symbols_;
    std::string errorCode_;
    nlohmann::json errorData_;
    QString unit_, path_;
    bool canUndo_ = false, canRedo_ = false;
    std::uint64_t version_ = 0, savedVersion_ = 0;
};
