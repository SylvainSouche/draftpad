#include "Core.h"

#include <dp/Error.h>
#include <dp/Plugin.h>
#include <dp/Registry.h>
#include <dp/Session.h>

#include <cmath>

using json = nlohmann::json;

namespace {

QPointF pointOf(const json &v) { return {v.at(0).get<double>(),
                                         v.at(1).get<double>()}; }

double paramNamed(const json &f, const char *name, double fallback)
{
    const json &names = f.value("paramNames", json::array());
    for (std::size_t i = 0; i < names.size(); ++i)
        if (names[i] == name && i < f["params"].size())
            return f["params"][i].get<double>();
    return fallback;
}

Shape shapeOf(const json &f)
{
    Shape s;
    s.id = f.at("id").get<std::string>();
    s.name = QString::fromStdString(f.value("name", ""));
    s.type = QString::fromStdString(f.value("type", ""));
    s.role = QString::fromStdString(f.value("role", ""));
    s.anonymous = f.value("anonymous", false);
    s.construction = f.value("construction", false);
    s.active = f.value("active", true);
    s.data = f;
    const json &v = f.value("vertices", json::object());
    const json &props = f.value("props", json::object());
    try {
        if (s.type == "point") {
            s.kind = Shape::Kind::Point;
            s.a = {f["params"][0].get<double>(), f["params"][1].get<double>()};
        } else if (s.type == "line" && v.contains("start")) {
            s.kind = Shape::Kind::Line;
            s.a = pointOf(v["start"]);
            s.b = pointOf(v["end"]);
            s.infinite = props.value("infinite", false);
        } else if (s.type == "circle" && v.contains("center")) {
            s.kind = Shape::Kind::Circle;
            s.a = pointOf(v["center"]);
            s.radius = paramNamed(f, "r", 0);
        } else if (s.type == "arc" && v.contains("center")) {
            s.kind = Shape::Kind::Arc;
            s.a = pointOf(v["center"]);
            QPointF p = pointOf(v["start"]) - s.a, q = pointOf(v["end"]) - s.a;
            s.radius = std::hypot(p.x(), p.y());
            s.start = std::atan2(p.y(), p.x()) * 180 / M_PI;
            double end = std::atan2(q.y(), q.x()) * 180 / M_PI;
            s.sweep = std::fmod(end - s.start + 720, 360);
            if (s.sweep < 1e-9)
                s.sweep = 360;
        } else if (s.type == "guide") {
            s.kind = Shape::Kind::Guide;
            s.vertical = props.value("orientation", "") == "vertical";
            s.position = paramNamed(f, "position", 0);
        }
    } catch (const json::exception &) {
        s.kind = Shape::Kind::Other;
    }
    return s;
}

} // namespace

Core::Core(QObject *parent)
    : QObject(parent), registry_(std::make_unique<dp::Registry>())
{
    dp::registerCoreCommands(*registry_);
    session_ = std::make_unique<dp::Session>(*registry_);
    refresh();
}

Core::~Core() = default;

int Core::loadPlugins(const QString &dir)
{
    int n = 0;
    for (const dp::PluginLoadResult &r :
         dp::PluginLoader::loadDirectory(dir.toStdString(), *registry_))
        n += r.loaded ? 1 : 0;
    return n;
}

std::optional<json> Core::run(const std::string &command, const json &params)
{
    std::optional<json> result;
    try {
        result = session_->execute(command, params);
    } catch (const dp::Error &e) {
        emit failed(QString::fromStdString(e.what()));
    } catch (const std::exception &e) {
        emit failed(QString::fromStdString(e.what()));
    }
    bool document = command.rfind("document.", 0) == 0;
    if (result && (command == "document.save" || command == "document.open" ||
                   command == "document.new" || command == "document.close"))
        savedVersion_ = session_->version();
    if (session_->version() != version_ || document) {
        refresh();
        emit changed();
    }
    return result;
}

void Core::refresh()
{
    version_ = session_->version();
    shapes_.clear();
    try {
        for (const json &f : session_->execute("feature.list", json::object()))
            shapes_.push_back(shapeOf(f));
        json info = session_->execute("document.info", json::object());
        unit_ = QString::fromStdString(info.value("unit", ""));
        path_ = QString::fromStdString(info.value("path", ""));
        canUndo_ = info.value("canUndo", false);
        canRedo_ = info.value("canRedo", false);
    } catch (const dp::Error &e) {
        emit failed(QString::fromStdString(e.what()));
    }
}

const Shape *Core::shape(const std::string &id) const
{
    for (const Shape &s : shapes_)
        if (s.id == id)
            return &s;
    return nullptr;
}

bool Core::modified() const { return version_ != savedVersion_; }

std::vector<PointTarget> Core::pointTargets() const
{
    std::vector<PointTarget> v;
    for (const Shape &s : shapes_) {
        if (!s.active)
            continue;
        if (s.kind == Shape::Kind::Point) {
            v.push_back({s.a, s.id, s.name});
            continue;
        }
        // Vertices of other features; those that are points already
        // (a line's ends) are found as points.
        for (const auto &[name, p] :
             s.data.value("vertices", json::object()).items()) {
            QPointF at = pointOf(p);
            bool isPoint = false;
            for (const Shape &o : shapes_)
                if (o.kind == Shape::Kind::Point && o.active &&
                    std::hypot(o.a.x() - at.x(), o.a.y() - at.y()) < 1e-9)
                    isPoint = true;
            if (!isPoint)
                v.push_back({at, {{"feature", s.id}, {"vertex", name}},
                             QString::fromStdString(name) + "(" +
                                 (s.name.isEmpty() ? s.type : s.name) +
                                 ")"});
        }
    }
    return v;
}
