// The one way from the window to the model: commands, and what they
// say of the drawing, kept for drawing it.
#include "Core.h"

#include <dp/Error.h>
#include <dp/LocalServer.h>
#include <dp/Plugin.h>
#include <dp/Registry.h>
#include <dp/Session.h>
#include <dp/Units.h>

#include <QTimer>

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <numbers>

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
    s.hidden = f.value("hidden", false);
    s.layer = f.value("layer", "");
    s.tab = f.value("tab", "");
    s.data = f;
    // @impl 0f87-6b1c-26e7-7408
    const json style = f.value("style", json::object());
    if (style.contains("color"))
        s.graphics.color =
            QColor(QString::fromStdString(style["color"].get<std::string>()));
    s.graphics.line = QString::fromStdString(style.value("line", ""));
    s.graphics.width = style.value("width", 0.0);
    s.graphics.point = QString::fromStdString(style.value("point", ""));
    s.graphics.size = style.value("size", 0.0);
    // @impl 0f87-6b1c-3f2d-be22
    s.graphics.marker = style.value("marker", "");
    if (style.contains("annotation")) {
        const json &a = style["annotation"];
        auto &g = s.graphics.annotation;
        g.symbol = a.value("symbol", "");
        const json offset = a.value("offset", json::array({0, 0}));
        g.offset = {offset[0].get<double>(), offset[1].get<double>()};
        g.drawingUnit = a.value("unit", "px") == "drawing";
        g.size = a.value("size", g.drawingUnit ? 10.0 : 24.0);
        g.leader = a.value("leader", false);
    }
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
        } else if ((s.type == "face" || s.type == "jamb") &&
                   v.contains("start")) {
            // @impl 0f87-6b22-88ef-7110
            s.kind = Shape::Kind::Line;
            s.a = pointOf(v["start"]);
            s.b = pointOf(v["end"]);
            s.face = true;
        } else if (s.isWall() || s.isOpening()) {
            // @impl 0f87-6b23-d30e-854b
            const json areas = f.value("areas", json::array());
            for (const json &a : areas) {
                QPolygonF polygon;
                for (const json &p : a)
                    polygon << pointOf(p);
                s.areas.push_back(polygon);
            }
            s.problem = QString::fromStdString(f.value("problem", ""));
        } else if (s.type == "circle" && v.contains("center")) {
            s.kind = Shape::Kind::Circle;
            s.a = pointOf(v["center"]);
            s.radius = paramNamed(f, "r", 0);
        } else if (s.type == "arc" && v.contains("center")) {
            s.kind = Shape::Kind::Arc;
            s.a = pointOf(v["center"]);
            QPointF p = pointOf(v["start"]) - s.a, q = pointOf(v["end"]) - s.a;
            s.radius = std::hypot(p.x(), p.y());
            s.start = std::atan2(p.y(), p.x()) * 180 / std::numbers::pi;
            double end = std::atan2(q.y(), q.x()) * 180 / std::numbers::pi;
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

std::optional<QPointF> Shape::placeProp(const char *key) const
{
    const auto props = data.find("props");
    if (props == data.end() || !props->is_object())
        return std::nullopt;
    const auto at = props->find(key);
    if (at == props->end() || !at->is_array() || at->size() != 2 ||
        !(*at)[0].is_number() || !(*at)[1].is_number())
        return std::nullopt;
    return pointOf(*at);
}

std::string Shape::prop(const char *key) const
{
    const auto props = data.find("props");
    if (props == data.end())
        return {};
    const auto v = props->find(key);
    return v != props->end() && v->is_string() ? v->get<std::string>()
                                               : std::string();
}

std::vector<std::string> Shape::inputKinds() const
{
    switch (kind) {
    case Kind::Point:
        return {"point", "feature"};
    case Kind::Line:
    case Kind::Guide:
        return {"line", "curve", "feature"};
    case Kind::Circle:
    case Kind::Arc:
        return {"circle", "curve", "feature"};
    case Kind::Other:
        break;
    }
    return {};
}

Core::Core(QObject *parent)
    : QObject(parent), registry_(std::make_unique<dp::Registry>())
{
    dp::registerCoreCommands(*registry_);
    session_ = std::make_unique<dp::Session>(*registry_);
    // @impl 0f87-6b19-e83a-3cd4
    // The fixed frame: a point and two axes, fully constrained.
    auto frame = [](const char *id, const QString &name, const char *type,
                    Shape::Kind kind, QPointF b) {
        Shape s;
        s.kind = kind;
        s.id = std::string("frame:") + id;
        s.name = name;
        s.type = type;
        s.role = "frame";
        s.b = b;
        s.infinite = kind == Shape::Kind::Line;
        s.data = {{"state", "full"}};
        return s;
    };
    frames_ = {frame("origin", tr("Origin"), "origin", Shape::Kind::Point,
                     {0, 0}),
               frame("x-axis", tr("X axis"), "axis", Shape::Kind::Line,
                     {1, 0}),
               frame("y-axis", tr("Y axis"), "axis", Shape::Kind::Line,
                     {0, 1})};
    refresh();
}

Core::~Core() = default;

// @impl 0f87-6b1a-4b77-4b19
QString Core::serve(const QString &path)
{
    try {
        std::string where = path.isEmpty()
                                ? dp::LocalServer::defaultSocketPath()
                                : path.toStdString();
        server_ = std::make_unique<dp::LocalServer>(*session_, where, false);
    } catch (const dp::Error &e) {
        emit failed(QString::fromStdString(e.what()));
        return QString();
    }
    if (session_->lease() && session_->lease()->client == dp::kLocalClient)
        session_->releaseLease();
    // The requests run here, on the GUI's thread, between its events;
    // what they change shows at once.
    serving_ = new QTimer(this);
    connect(serving_, &QTimer::timeout, this, [this] {
        if (holding_)
            return;
        try {
            server_->step(0);
        } catch (const std::exception &e) {
            // No more requests; the GUI goes on.
            serving_->stop();
            emit failed(tr("The socket failed: %1").arg(e.what()));
            return;
        }
        sync();
    });
    serving_->start(20);
    return socketPath();
}

void Core::sync()
{
    // A script's tab.activate or layer.setCurrent changes no version, but
    // changes what is shown.
    const dp::Document &doc = session_->mainDocument();
    std::pair<std::uint64_t, std::uint64_t> view{doc.activeTab(),
                                                 doc.currentLayer()};
    if (session_->version() == version_ && view == viewState_)
        return;
    viewState_ = view;
    refresh();
    emit changed();
}

void Core::addCommand(std::unique_ptr<dp::Command> command)
{
    registry_->addCommand(std::move(command));
}

const std::string *Core::symbolSource(const std::string &key)
{
    auto it = symbols_.find(key);
    if (it == symbols_.end()) {
        std::optional<std::string> svg;
        try {
            svg = session_->execute("symbol.get", {{"key", key}})["svg"];
        } catch (const dp::Error &) {
            // unknown: nothing to draw
        }
        it = symbols_.emplace(key, std::move(svg)).first;
    }
    return it->second ? &*it->second : nullptr;
}

QString Core::socketPath() const
{
    return server_ ? QString::fromStdString(server_->socketPath())
                   : QString();
}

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
    // @impl 0f87-6b1a-4b77-4b19
    // The GUI takes the lease for the length of its own command, on the
    // fly, and gives it back, so that scripts get it in between; while
    // a script holds it, the GUI's changes are refused.
    const auto &lease = session_->lease();
    bool held = lease && lease->client == dp::kLocalClient;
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
    // Documents, and tabs and layers: what is current is no change of
    // the drawing, but changes what is shown.
    if (!held && session_->lease() &&
        session_->lease()->client == dp::kLocalClient)
        session_->releaseLease();
    bool document = command.rfind("document.", 0) == 0 ||
                    command.rfind("tab.", 0) == 0 ||
                    command.rfind("layer.", 0) == 0;
    if (result && (command == "document.save" || command == "document.open" ||
                   command == "document.new" || command == "document.close"))
        savedVersion_ = session_->version();
    if (command.rfind("library.", 0) == 0)
        symbols_.clear();
    if (session_->version() != version_ || document) {
        refresh();
        emit changed();
    }
    return result;
}

// @impl 0f87-6b23-d30e-854b
std::optional<json> Core::openingAt(const json &params) const
{
    try {
        return session_->execute("geometry.openingAt", params);
    } catch (const dp::Error &) {
        return std::nullopt;
    }
}

void Core::refresh()
{
    std::vector<std::string> before = selection_;
    version_ = session_->version();
    symbols_.clear();
    shapes_.clear();
    places_.clear();
    try {
        for (const json &f :
             session_->execute("feature.list", json::object())) {
            shapes_.push_back(shapeOf(f));
            places_[shapes_.back().id] = shapes_.size() - 1;
        }
        // @impl 0f87-6b22-88ef-7110
        // The lines that walls are on.
        std::set<std::string> axes;
        // The walls openings are in.
        std::map<std::string, std::string> walls;
        for (const Shape &s : shapes_) {
            if (s.active && s.isWall())
                axes.insert(s.data["refs"][0].get<std::string>());
            if (s.isOpening())
                walls[s.id] = s.data["refs"][0].get<std::string>();
        }
        for (Shape &s : shapes_) {
            s.axis = axes.count(s.id) > 0;
            if (!s.face && !s.isOpening())
                continue;
            // The faces after an opening are its wall's.
            s.owner = s.data["refs"][0].get<std::string>();
            if (auto it = walls.find(s.owner);
                s.type == "face" && it != walls.end())
                s.owner = it->second;
        }
        // Kept: a range over a member of a temporary would outlive it.
        const json list = session_->execute("tab.list", json::object());
        tabs_.clear();
        for (const json &t : list["tabs"]) {
            TabInfo ti{t["id"], QString::fromStdString(t["name"]),
                       t["active"], {}};
            for (const json &l : t["layers"])
                ti.layers.push_back({l["id"],
                                     QString::fromStdString(l["name"]),
                                     l["visible"], l["current"]});
            tabs_.push_back(std::move(ti));
        }
        json info = session_->execute("document.info", json::object());
        unit_ = QString::fromStdString(info.value("unit", ""));
        path_ = QString::fromStdString(info.value("path", ""));
        canUndo_ = info.value("canUndo", false);
        canRedo_ = info.value("canRedo", false);
        over_.clear();
        for (const json &id : info["solve"].value("overConstraints",
                                                  json::array()))
            over_.insert(id.get<std::string>());
        findGroups();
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

// @impl 0f87-6b19-e83a-7df9
void Core::findGroups()
{
    // Features linked by references fall in one group; a group with
    // geometry, all of it fully constrained, has no degree of freedom
    // left. Guides and the frame are fixed: they link nothing.
    std::map<std::string, std::string> up;
    std::function<std::string(const std::string &)> root =
        [&](const std::string &id) -> std::string {
        auto it = up.find(id);
        if (it == up.end() || it->second == id)
            return id;
        return it->second = root(it->second);
    };
    auto join = [&](const std::string &a, const std::string &b) {
        up.try_emplace(a, a);
        up.try_emplace(b, b);
        up[root(a)] = root(b);
    };
    for (const Shape &s : shapes_) {
        up.try_emplace(s.id, s.id);
        for (const json &r : s.data.value("refs", json::array()))
            if (r.is_string())
                if (const Shape *t = shape(r.get<std::string>());
                    t && t->role != "guide")
                    join(s.id, t->id);
    }
    std::map<std::string, bool> full;
    for (const Shape &s : shapes_)
        if (s.role == "geometry") {
            auto [it, fresh] = full.try_emplace(root(s.id), true);
            it->second = it->second && s.data.value("state", "") == "full";
        }
    fullGroup_.clear();
    for (const Shape &s : shapes_)
        if (auto it = full.find(root(s.id)); it != full.end() && it->second)
            fullGroup_.insert(s.id);
}

const TabInfo &Core::activeTab() const
{
    // Before the first refresh, or if it failed: no tab yet.
    static const TabInfo none{{}, {}, true, {LayerInfo{}}};
    for (const TabInfo &t : tabs_)
        if (t.active)
            return t;
    return tabs_.empty() ? none : tabs_.front();
}

const LayerInfo &Core::currentLayer() const
{
    const TabInfo &t = activeTab();
    for (const LayerInfo &l : t.layers)
        if (l.current)
            return l;
    static const LayerInfo none;
    return t.layers.empty() ? none : t.layers.front();
}

const TabInfo *Core::tabOfLayer(const std::string &layer) const
{
    for (const TabInfo &t : tabs_)
        for (const LayerInfo &l : t.layers)
            if (l.id == layer)
                return &t;
    return nullptr;
}

const LayerInfo *Core::layer(const std::string &id) const
{
    for (const TabInfo &t : tabs_)
        for (const LayerInfo &l : t.layers)
            if (l.id == id)
                return &l;
    return nullptr;
}

bool Core::onActiveTab(const Shape &s) const
{
    return s.tab.empty() || s.tab == activeTab().id;
}

// @impl 0f87-6b1a-a49c-c727
bool Core::shown(const Shape &s) const
{
    if (isFrame(s.id))
        return true;
    if (s.hidden != showing_.hidden)
        return false;
    const LayerInfo *l = layer(s.layer);
    return showing_.allLayers || !l || l->visible;
}

void Core::setShowing(const Showing &s)
{
    if (s == showing_)
        return;
    showing_ = s;
    emit changed(); // the view and the tree show something else
}

std::vector<const Shape *> Core::drawingOrder() const
{
    std::vector<const Shape *> order;
    for (const Shape &s : shapes_)
        if (s.active && onActiveTab(s) && shown(s))
            order.push_back(&s);
    std::stable_sort(order.begin(), order.end(),
                     [this](const Shape *a, const Shape *b) {
                         return layerRank(*a) > layerRank(*b);
                     });
    return order;
}

double Core::mmPerUnit() const
{
    try {
        return dp::unitInMm(unit_.toStdString());
    } catch (const dp::Error &) {
        return 1; // a unit this version does not know
    }
}

int Core::layerRank(const Shape &s) const
{
    if (const TabInfo *t = tabOfLayer(s.layer))
        for (std::size_t i = 0; i < t->layers.size(); ++i)
            if (t->layers[i].id == s.layer)
                return int(i);
    return 0;
}

json Core::refOf(const std::string &id)
{
    if (isFrame(id))
        return json{{"frame", id.substr(6)}};
    return id;
}

std::vector<std::string> Core::selectedFeatures() const
{
    std::vector<std::string> ids;
    for (const std::string &id : selection_)
        if (!isFrame(id))
            ids.push_back(id);
    return ids;
}

const Shape *Core::shape(const std::string &id) const
{
    for (const Shape &s : frames_)
        if (s.id == id)
            return &s;
    // @impl 0f87-6b38-fd8a-aac2
    const auto it = places_.find(id);
    return it == places_.end() ? nullptr : &shapes_[it->second];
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
                               {"tolerance", tolerance},
                               {"hidden", showing_.hidden},
                               {"allLayers", showing_.allLayers},
                               {"otherTabs", showing_.otherTabs}});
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
