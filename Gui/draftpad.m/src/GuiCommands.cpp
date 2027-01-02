// The window as commands, for scripts and agents.
#include "GuiCommands.h"

#include "Core.h"
#include "MainWindow.h"
#include "ToolController.h"
#include "ViewPort.h"
#include "Viewer.h"

#include <dp/Command.h>
#include <dp/CommandArgs.h>
#include <dp/Error.h>
#include <dp/Schema.h>
#include <dp/Session.h>

#include <QBuffer>
#include <QFileInfo>
#include <QPageSize>

#include <algorithm>
#include <functional>
#include <utility>

namespace arg = dp::schema;
using json = nlohmann::json;
using dp::Access;

namespace {

/// The papers a PDF can have, by name.
const std::vector<std::pair<std::string, QPageSize::PageSizeId>> kPapers = {
    {"A4", QPageSize::A4},         {"A3", QPageSize::A3},
    {"A2", QPageSize::A2},         {"A1", QPageSize::A1},
    {"A0", QPageSize::A0},         {"A5", QPageSize::A5},
    {"Letter", QPageSize::Letter}, {"Legal", QPageSize::Legal},
    {"Tabloid", QPageSize::Tabloid}};

json pair(double a, double b) { return json::array({a, b}); }

/// The commands of one window.
class GuiCommands {
public:
    GuiCommands(Core &core, MainWindow &window)
        : core_(core), window_(window), port_(window.port()),
          tools_(window.tools())
    {
    }

    json view(const json &) const;
    json setView(const json &p) const;
    json fit(const json &p) const;
    json zoom(const json &p) const;
    json undoView(const json &) const;
    json redoView(const json &) const;
    json show(const json &p) const;
    json image(const json &) const;
    json exportPdf(const json &p) const;
    json selection(const json &) const;
    json select(const json &p) const;
    json tool(const json &) const;
    json setTool(const json &p) const;

    double length(const json &v) const;
    QPointF position(const json &v) const;
    /// A feature by id or name, or of the frame, as the GUI has it.
    std::string idOf(const json &v) const;

private:
    Core &core_;
    MainWindow &window_;
    ViewPort &port_;
    ToolController &tools_;
};

double GuiCommands::length(const json &v) const
{
    return dp::valueArg(v, dp::ValueKind::Length,
                        core_.unit().toStdString());
}

QPointF GuiCommands::position(const json &v) const
{
    if (!v.is_array() || v.size() != 2)
        throw dp::Error("bad-params", "a position is [x, y]");
    return {length(v[0]), length(v[1])};
}

std::string GuiCommands::idOf(const json &v) const
{
    if (v.is_string() && Core::isFrame(v) && core_.shape(v))
        return v;
    const std::string id = dp::idToString(
        dp::featureArg(core_.session().mainDocument(), v));
    if (!core_.shape(id))
        throw dp::Error("unknown-feature", "no feature " + id);
    return id;
}

// --- the view --------------------------------------------------------

json GuiCommands::view(const json &) const
{
    const QSizeF size = port_.size();
    const QPointF a = port_.toWorld({0, size.height()});
    const QPointF b = port_.toWorld({size.width(), 0});
    const Core::Showing &s = core_.showing();
    return {{"center",
             pair(port_.state().center.x(), port_.state().center.y())},
            {"scale", port_.scale()},
            {"ratio", port_.ratio()},
            {"size", pair(size.width(), size.height())},
            {"box", {a.x(), a.y(), b.x(), b.y()}},
            {"canUndo", port_.canUndo()},
            {"canRedo", port_.canRedo()},
            {"hidden", s.hidden},
            {"allLayers", s.allLayers},
            {"otherTabs", s.otherTabs}};
}

json GuiCommands::setView(const json &p) const
{
    ViewState to = port_.state();
    if (p.contains("scale") && p.contains("ratio"))
        throw dp::Error("bad-params", "give the scale or the ratio");
    if (p.contains("center"))
        to.center = position(p["center"]);
    auto positive = [&p](const char *key) {
        const double v = p[key].get<double>();
        if (!(v > 0))
            throw dp::Error("bad-value",
                            std::string("the ") + key + " is positive");
        return v;
    };
    if (p.contains("scale"))
        to.scale = positive("scale");
    if (p.contains("ratio"))
        to.scale *= positive("ratio") / port_.ratio();
    port_.set(to);
    return view(p);
}

json GuiCommands::fit(const json &p) const
{
    if (!p.contains("ids")) {
        tools_.showAll();
        return view(p);
    }
    // As Zoom on Selection does, the selection being left as it is.
    const std::vector<std::string> before = core_.selection();
    select(p);
    tools_.showSelection();
    core_.setSelection(before);
    return view(p);
}

json GuiCommands::zoom(const json &p) const
{
    const double factor = dp::required(p, "factor");
    if (!(factor > 0))
        throw dp::Error("bad-value", "the factor is positive");
    port_.zoom(factor);
    return view(p);
}

json GuiCommands::undoView(const json &p) const
{
    port_.undo();
    return view(p);
}

json GuiCommands::redoView(const json &p) const
{
    port_.redo();
    return view(p);
}

json GuiCommands::show(const json &p) const
{
    Core::Showing s = core_.showing();
    s.hidden = p.value("hidden", s.hidden);
    s.allLayers = p.value("allLayers", s.allLayers);
    s.otherTabs = p.value("otherTabs", s.otherTabs);
    core_.setShowing(s);
    return view(p);
}

json GuiCommands::image(const json &p) const
{
    QByteArray png;
    QBuffer to(&png);
    to.open(QIODevice::WriteOnly);
    if (!window_.viewer().grab().save(&to, "PNG"))
        throw dp::Error("no-image", "the view could not be drawn");
    json out = view(p);
    out["image"] = {{"mimeType", "image/png"},
                    {"data", png.toBase64().toStdString()}};
    return out;
}

json GuiCommands::exportPdf(const json &p) const
{
    const std::string path = dp::required(p, "path");
    const std::string paper = p.value("paper", "A4");
    const auto it =
        std::find_if(kPapers.begin(), kPapers.end(),
                     [&](const auto &k) { return k.first == paper; });
    if (it == kPapers.end())
        throw dp::Error("bad-value", "no paper " + paper);
    const double ratio = p.value("ratio", 0.01);
    if (!(ratio > 0))
        throw dp::Error("bad-value", "the ratio is positive");
    const bool portrait = p.value("orientation", "landscape") == "portrait";
    if (!p.value("force", false) && QFileInfo::exists(
                                        QString::fromStdString(path)))
        throw dp::Error("file-exists", path + " exists; force replaces it");
    if (!window_.exportPdf(QString::fromStdString(path),
                           QPageSize(it->second),
                           portrait ? QPageLayout::Portrait
                                    : QPageLayout::Landscape,
                           ratio, p.value("constraints", false)))
        throw dp::Error("write-failed", "could not write " + path);
    return {{"path", path}, {"paper", paper}, {"ratio", ratio}};
}

// --- the selection and the tool --------------------------------------

json GuiCommands::selection(const json &) const
{
    return {{"ids", core_.selection()}};
}

json GuiCommands::select(const json &p) const
{
    std::vector<std::string> ids;
    if (p.value("add", false))
        ids = core_.selection();
    for (const json &id : dp::required(p, "ids"))
        ids.push_back(idOf(id));
    core_.setSelection(std::move(ids));
    return selection(p);
}

json GuiCommands::tool(const json &) const
{
    json tools = json::array();
    for (int i = 0; i < int(Tool::Plugin); ++i)
        tools.push_back(toolName(Tool(i)));
    for (const json &t : core_.tools())
        tools.push_back(t["name"]);
    const bool plugin = tools_.tool() == Tool::Plugin;
    return {{"tool", plugin ? tools_.plugin().value("name", "")
                            : std::string(toolName(tools_.tool()))},
            {"keep", tools_.persistent()},
            {"tools", tools}};
}

json GuiCommands::setTool(const json &p) const
{
    const std::string name = dp::required(p, "tool");
    const bool keep = p.value("keep", false);
    const auto own = toolNamed(name);
    if (own && *own != Tool::Plugin) {
        tools_.setTool(*own, keep);
        return tool(p);
    }
    for (const json &t : core_.tools())
        if (t["name"] == name) {
            tools_.setPluginTool(t, keep);
            return tool(p);
        }
    throw dp::Error("unknown-tool", "no tool " + name);
}

// --- registering them ------------------------------------------------

/// Refuses to let another client than the user drive the window unless
/// its lease covers it.
void requireWindow(dp::Session &s)
{
    if (s.currentClient() == dp::kLocalClient)
        return;
    const auto &lease = s.lease();
    if (!lease || lease->client != s.currentClient() ||
        lease->scope == dp::LeaseScope::Model)
        throw dp::Error("no-lease", "driving the window needs a lease of "
                                    "scope gui or both");
}

using Method = json (GuiCommands::*)(const json &) const;

/// Adds commands that run methods on a window that is up to date.
struct Adder {
    Core &core;
    std::shared_ptr<GuiCommands> commands;

    void add(const char *name, const char *what, json schema, Access access,
             Method method, bool drives) const
    {
        core.addCommand(std::make_unique<dp::SimpleCommand>(
            name, what, std::move(schema), access,
            [core = &core, commands = commands, method,
             drives](dp::Session &s, const json &p) {
                if (drives)
                    requireWindow(s);
                core->sync();
                return ((*commands).*method)(p);
            }));
    }
    void reads(const char *name, const char *what, Method method) const
    {
        add(name, what, arg::object(), Access::Reads, method, false);
    }
    void drives(const char *name, const char *what, json schema,
                Method method) const
    {
        add(name, what, std::move(schema), Access::State, method, true);
    }
};

void addViewCommands(const Adder &a)
{
    a.reads("view.get",
            "What the window shows: the center, the scale (pixels a unit), "
            "the ratio on paper (0.01 for 1:100), the size in pixels, the "
            "box seen [x0, y0, x1, y1], and which features show",
            &GuiCommands::view);
    a.reads("view.image",
            "A picture of the drawing as the window shows it, with what "
            "view.get gives", &GuiCommands::image);
    a.drives("view.set", "Moves the view, or sets its scale",
             arg::object(
                 {{"center", arg::position("The place to center, [x, y]")},
                  {"scale", arg::number("Pixels a drawing unit")},
                  {"ratio", arg::number("The scale on paper instead: 0.01 "
                                        "for 1:100")}}),
             &GuiCommands::setView);
    a.drives("view.fit", "Shows the whole drawing, or some features",
             arg::object({{"ids", arg::features("What to show; all by "
                                                "default")}}),
             &GuiCommands::fit);
    a.drives("view.zoom", "Zooms about the center of the view",
             arg::object({{"factor", arg::number("How much larger: 2 for "
                                                 "twice, 0.5 for half")}},
                         {"factor"}),
             &GuiCommands::zoom);
    a.drives("view.undo", "Goes back to the view before", arg::object(),
             &GuiCommands::undoView);
    a.drives("view.redo", "Goes forward to the view after", arg::object(),
             &GuiCommands::redoView);
    a.drives(
        "view.show", "Sets which features the window shows",
        arg::object(
            {{"hidden", arg::flag("Whether the hidden features show, in "
                                  "place of the others")},
             {"allLayers", arg::flag("Whether hidden layers show too")},
             {"otherTabs", arg::flag("Whether the other tabs show, faint")}}),
        &GuiCommands::show);
    std::vector<std::string> papers;
    for (const auto &[name, id] : kPapers)
        papers.push_back(name);
    a.add("view.exportPdf",
          "Writes the drawing, centered, to a PDF of one page at a scale",
          arg::object(
              {{"path", arg::text("The file to write")},
               {"paper", arg::oneOf(papers, "The paper; A4 by default")},
               {"orientation", arg::oneOf({"landscape", "portrait"},
                                          "Landscape by default")},
               {"ratio", arg::number("The scale: 0.01 for 1:100, the "
                                     "default")},
               {"constraints",
                arg::flag("Whether the constraints are drawn too")},
               {"force", arg::flag("Whether to replace a file")}},
              {"path"}),
          Access::Files, &GuiCommands::exportPdf, false);
}

} // namespace

// @impl 0f87-6b30-e7c2-234d
void addGuiCommands(Core &core, MainWindow &window)
{
    const Adder a{core, std::make_shared<GuiCommands>(core, window)};
    addViewCommands(a);
    a.reads("selection.get",
            "The features selected in the window, in the order they were",
            &GuiCommands::selection);
    a.drives("selection.set",
             "Selects features in the window; the frame's are frame:origin, "
             "frame:x-axis and frame:y-axis",
             arg::object({{"ids", arg::features("What to select, none to "
                                                "clear it")},
                          {"add", arg::flag("Whether to keep what is "
                                            "selected")}},
                         {"ids"}),
             &GuiCommands::select);
    a.reads("tool.get", "The active tool, and those there are",
            &GuiCommands::tool);
    a.drives("tool.set",
             "Activates a tool, for the user to go on with; select ends one",
             arg::object({{"tool", arg::text("One of those of tool.get")},
                          {"keep", arg::flag("Whether it stays on after "
                                             "one use")}},
                         {"tool"}),
             &GuiCommands::setTool);
}
