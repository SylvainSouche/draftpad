/// @file Core.h
/// The GUI's link to the core: a session in the same process, driven
/// through the command API, and what it holds, as the GUI draws it.
#pragma once

#include <nlohmann/json.hpp>

#include <QObject>
#include <QPointF>
#include <QString>

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace dp {
class Registry;
class Session;
} // namespace dp

/// A feature as the GUI draws it, taken from what the core describes.
struct Shape {
    enum class Kind { Point, Line, Circle, Arc, Guide, Other };
    Kind kind = Kind::Other;
    std::string id;
    QString name, type, role;
    bool anonymous = false;
    bool construction = false;
    bool active = true;
    QPointF a, b;        ///< A point; a line's ends; a circle's center.
    double radius = 0;   ///< Circle and arc.
    double start = 0;    ///< Arc: start angle, degrees.
    double sweep = 0;    ///< Arc: counterclockwise sweep, degrees.
    bool infinite = false;
    bool vertical = false; ///< Guide.
    double position = 0;   ///< Guide: x of a vertical one, y otherwise.
    nlohmann::json data;   ///< The core's description.
};

/// A place a point input can take: an existing point, or a vertex of
/// a feature, as the core designates it.
struct PointTarget {
    QPointF at;
    nlohmann::json input; ///< "id", or {"feature": id, "vertex": name}
    QString label;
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

    /// The features, in creation order.
    const std::vector<Shape> &shapes() const { return shapes_; }
    /// The shape of an id, or null.
    const Shape *shape(const std::string &id) const;
    /// The places a point input can snap to.
    std::vector<PointTarget> pointTargets() const;

    QString unit() const { return unit_; }
    QString path() const { return path_; }
    bool canUndo() const { return canUndo_; }
    bool canRedo() const { return canRedo_; }
    /// Whether the drawing changed since it was opened or saved.
    bool modified() const;

    dp::Session &session() { return *session_; }

signals:
    /// The drawing changed: shapes, unit, file or undo state.
    void changed();
    /// A command failed; the message is for the user.
    void failed(const QString &message);

private:
    void refresh();

    std::unique_ptr<dp::Registry> registry_;
    std::unique_ptr<dp::Session> session_;
    std::vector<Shape> shapes_;
    QString unit_, path_;
    bool canUndo_ = false, canRedo_ = false;
    std::uint64_t version_ = 0, savedVersion_ = 0;
};
