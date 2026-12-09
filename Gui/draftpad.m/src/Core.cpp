#include "Core.h"

#include <dp/Error.h>
#include <dp/Plugin.h>
#include <dp/Registry.h>
#include <dp/Session.h>

#include <algorithm>
#include <cmath>
#include <map>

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
    errorCode_.clear();
    errorData_ = nullptr;
    try {
        result = session_->execute(command, params);
    } catch (const dp::Error &e) {
        errorCode_ = e.code();
        errorData_ = e.data();
        emit failed(QString::fromStdString(e.what()));
    } catch (const std::exception &e) {
        errorCode_ = "error";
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
    std::vector<std::string> before = selection_;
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
        over_.clear();
        for (const json &id : info["solve"].value("overConstraints",
                                                  json::array()))
            over_.insert(id.get<std::string>());
    } catch (const dp::Error &e) {
        emit failed(QString::fromStdString(e.what()));
    }
    // What is gone leaves the selection.
    std::erase_if(selection_, [this](const std::string &id) {
        return !shape(id);
    });
    if (selection_ != before)
        emit selectionChanged();
}

const std::vector<json> &Core::tools()
{
    if (!tools_) {
        tools_.emplace();
        if (auto r = run("tools.list"))
            for (const json &t : *r)
                tools_->push_back(t);
    }
    return *tools_;
}

const Shape *Core::shape(const std::string &id) const
{
    for (const Shape &s : shapes_)
        if (s.id == id)
            return &s;
    return nullptr;
}

bool Core::modified() const { return version_ != savedVersion_; }

// @impl 0f87-6b19-b088-ecd0
void Core::setSelection(std::vector<std::string> ids)
{
    std::vector<std::string> kept;
    for (std::string &id : ids)
        if (shape(id) &&
            std::find(kept.begin(), kept.end(), id) == kept.end())
            kept.push_back(std::move(id));
    if (kept == selection_)
        return;
    selection_ = std::move(kept);
    emit selectionChanged();
}

bool Core::selected(const std::string &id) const
{
    return std::find(selection_.begin(), selection_.end(), id) !=
           selection_.end();
}

Under Core::under(QPointF at, double tolerance)
{
    Under u;
    json r = {{"candidates", json::array()}, {"features", json::array()}};
    try {
        r = session_->execute("input.candidates",
                              {{"at", {at.x(), at.y()}},
                               {"tolerance", tolerance}});
    } catch (const dp::Error &) {
    }
    static const std::map<std::string, Candidate::Kind> kinds = {
        {"point", Candidate::Kind::Point},
        {"vertex", Candidate::Kind::Vertex},
        {"intersection", Candidate::Kind::Intersection},
        {"on", Candidate::Kind::On},
        {"free", Candidate::Kind::Free}};
    for (const json &c : r["candidates"]) {
        Candidate k;
        k.kind = kinds.at(c["kind"].get<std::string>());
        k.dof = c["dof"];
        k.at = pointOf(c["at"]);
        k.input = c["input"];
        k.anchors = c.value("anchors", json::array());
        k.label = QString::fromStdString(c.value("label", ""));
        u.candidates.push_back(std::move(k));
    }
    for (const json &f : r["features"])
        u.features.push_back(f["id"].get<std::string>());
    if (u.candidates.empty()) { // never without the free point
        Candidate free;
        free.at = at;
        free.input = json::array({at.x(), at.y()});
        u.candidates.push_back(free);
    }
    return u;
}
