// The commands of tabs and layers: a drawing's tabs (the levels of a
// house, say), each with its own layers (structure, fluids, ...).
// Deleting a tab or a layer deletes what is on it, and what refers to
// that from elsewhere goes through the deletion flow as for any
// deletion.
#include "CoreCommands.h"

#include <dp/CommandArgs.h>
#include <dp/Document.h>
#include <dp/Error.h>
#include <dp/Registry.h>
#include <dp/Schema.h>
#include <dp/Session.h>

namespace dp {

namespace arg = schema;

namespace {

json describeTab(const Document &doc, const Tab &t)
{
    json layers = json::array();
    for (const Layer &l : t.layers)
        layers.push_back({{"id", idToString(l.id)},
                          {"name", l.name},
                          {"visible", l.visible},
                          {"current", doc.currentLayer(t.id) == l.id},
                          {"features", doc.featuresOnLayer(l.id).size()}});
    return {{"id", idToString(t.id)},
            {"name", t.name},
            {"active", doc.activeTab() == t.id},
            {"currentLayer", idToString(doc.currentLayer(t.id))},
            {"layers", layers}};
}

std::size_t indexArg(const json &p)
{
    const json &i = required(p, "index");
    if (!i.is_number_integer() || i.get<long long>() < 0)
        throw Error("bad-params", "index is a position from 0");
    return i.get<std::size_t>();
}

/// tab.list
json listTabs(Session &s, const json &)
{
    const Document &doc = s.document();
    json tabs = json::array();
    for (const Tab &t : doc.tabs())
        tabs.push_back(describeTab(doc, t));
    return json{{"activeTab", idToString(doc.activeTab())},
                {"tabs", tabs}};
}

/// tab.create
json createTab(Session &s, const json &p)
{
    Document &doc = s.document();
    Id id = doc.addTab(p.value("name", std::string()));
    doc.setActiveTab(id);
    return describeTab(doc, *doc.findTab(id));
}

/// tab.rename
json renameTab(Session &s, const json &p)
{
    Document &doc = s.document();
    Id id = tabArg(doc, required(p, "tab"));
    doc.renameTab(id, required(p, "name").get<std::string>());
    return describeTab(doc, *doc.findTab(id));
}

/// tab.move
json moveTab(Session &s, const json &p)
{
    Document &doc = s.document();
    doc.moveTab(tabArg(doc, required(p, "tab")), indexArg(p));
    return json::object();
}

// @impl 0f87-6b19-f781-1cd0
/// tab.delete
json deleteTab(Session &s, const json &p)
{
    Document &doc = s.document();
    Id id = tabArg(doc, required(p, "tab"));
    if (doc.tabs().size() == 1)
        throw Error("last-tab", "a drawing keeps at least one tab");
    json result = deleteFeatures(doc, doc.featuresOnTab(id), p);
    // What the resolution cascaded into may be on this tab only.
    doc.removeTab(id);
    return result;
}

/// tab.activate
json activateTab(Session &s, const json &p)
{
    Document &doc = s.document();
    Id id = tabArg(doc, required(p, "tab"));
    doc.setActiveTab(id);
    return describeTab(doc, *doc.findTab(id));
}

// @impl 0f87-6b19-f781-c154
/// layer.create
json createLayer(Session &s, const json &p)
{
    Document &doc = s.document();
    Id tab = p.contains("tab") ? tabArg(doc, p.at("tab"))
                               : doc.activeTab();
    Id id = doc.addLayer(tab, p.value("name", std::string()));
    doc.setCurrentLayer(id);
    return describeTab(doc, *doc.findTab(tab));
}

/// layer.rename
json renameLayer(Session &s, const json &p)
{
    Document &doc = s.document();
    Id id = layerArg(doc, required(p, "layer"));
    doc.renameLayer(id, required(p, "name").get<std::string>());
    return describeTab(doc, *doc.tabOfLayer(id));
}

/// layer.move
json moveLayer(Session &s, const json &p)
{
    Document &doc = s.document();
    Id id = layerArg(doc, required(p, "layer"));
    doc.moveLayer(id, indexArg(p));
    return describeTab(doc, *doc.tabOfLayer(id));
}

// @impl 0f87-6b19-f781-1cd0
/// layer.setVisible
json setLayerVisible(Session &s, const json &p)
{
    Document &doc = s.document();
    Id id = layerArg(doc, required(p, "layer"));
    doc.setLayerVisible(id, required(p, "visible").get<bool>());
    return describeTab(doc, *doc.tabOfLayer(id));
}

// @impl 0f87-6b19-f781-1cd0
/// layer.setCurrent
json setCurrentLayer(Session &s, const json &p)
{
    Document &doc = s.document();
    Id id = layerArg(doc, required(p, "layer"));
    doc.setCurrentLayer(id);
    doc.setActiveTab(doc.tabOfLayer(id)->id);
    return describeTab(doc, *doc.tabOfLayer(id));
}

// @impl 0f87-6b19-f781-1cd0
/// layer.delete
json deleteLayer(Session &s, const json &p)
{
    Document &doc = s.document();
    Id id = layerArg(doc, required(p, "layer"));
    if (doc.tabOfLayer(id)->layers.size() == 1)
        throw Error("last-layer", "a tab keeps at least one layer");
    json result = deleteFeatures(doc, doc.featuresOnLayer(id), p);
    doc.removeLayer(id);
    return result;
}

} // namespace

// @impl 0f87-6b19-f781-1cd0
void addTabCommands(Registry &r)
{
    r.addCommand(
        "tab.list",
        "Lists the tabs, in their order, each with its layers top first, which "
        "tab is active and which layer of each is current",
        arg::object(), Access::Reads, listTabs);
    r.addCommand(
        "tab.create",
        "Adds a tab after the others, with one layer named Default, and makes "
        "it active; its name is TabN unless given",
        arg::object({{"name", arg::text("Its name")}}),
        Access::Adds, createTab);
    r.addCommand(
        "tab.rename", "Renames a tab",
        arg::object({{"tab", arg::text("The tab, by its id or its name")},
                     {"name", arg::text("Its new name")}}, {"tab", "name"}),
        Access::Edits, renameTab);
    r.addCommand(
        "tab.move", "Moves a tab to a position, from 0",
        arg::object({{"tab", arg::text("The tab, by its id or its name")},
                     {"index", arg::index("Its new position, from 0")}},
                    {"tab", "index"}),
        Access::Edits, moveTab);
    r.addCommand(
        "tab.delete",
        "Deletes a tab and everything on it; what refers to that from other "
        "tabs is resolved as by feature.delete (cascade, resolve). The last "
        "tab stays",
        arg::object({{"tab", arg::text("The tab, by its id or its name")},
                     {"cascade", arg::cascade()},
                     {"resolve", arg::resolve()}}, {"tab"}),
        Access::Edits, deleteTab);
    r.addCommand(
        "tab.activate", "Makes a tab the active one",
        arg::object({{"tab", arg::text("The tab, by its id or its name")}},
                    {"tab"}),
        Access::State, activateTab);
    r.addCommand(
        "layer.create",
        "Adds a layer at the top of a tab's list (the active tab's by default) "
        "and makes it current; its name is LayerN unless given",
        arg::object({{"tab", arg::text("The tab it goes in, by id or name")},
                     {"name", arg::text("Its name")}}),
        Access::Adds, createLayer);
    r.addCommand(
        "layer.rename", "Renames a layer",
        arg::object({{"layer", arg::text("The layer, by its id or its name")},
                     {"name", arg::text("Its new name")}}, {"layer", "name"}),
        Access::Edits, renameLayer);
    r.addCommand(
        "layer.move",
        "Moves a layer within its tab's list to a position, 0 the top",
        arg::object({{"layer", arg::text("The layer, by its id or its name")},
                     {"index", arg::index(
                         "Its new position, from 0, the top")}},
                    {"layer", "index"}),
        Access::Edits, moveLayer);
    r.addCommand(
        "layer.setVisible",
        "Shows or hides a layer: a hidden layer's features are still solved, "
        "but not offered as inputs on the canvas",
        arg::object({{"layer", arg::text("The layer, by its id or its name")},
                     {"visible", arg::flag("Whether it shows")}},
                    {"layer", "visible"}),
        Access::Edits, setLayerVisible);
    r.addCommand(
        "layer.setCurrent",
        "Makes a layer the current one of its tab, the one new features go on, "
        "and its tab the active one",
        arg::object({{"layer", arg::text("The layer, by its id or its name")}},
                    {"layer"}),
        Access::State, setCurrentLayer);
    r.addCommand(
        "layer.delete",
        "Deletes a layer and its features; what refers to them from other "
        "layers is resolved as by feature.delete (cascade, resolve). A tab's "
        "last layer stays",
        arg::object({{"layer", arg::text("The layer, by its id or its name")},
                     {"cascade", arg::cascade()},
                     {"resolve", arg::resolve()}}, {"layer"}),
        Access::Edits, deleteLayer);
}

} // namespace dp
