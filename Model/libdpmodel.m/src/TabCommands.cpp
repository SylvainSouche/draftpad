// The commands of tabs and layers: a drawing's tabs (the levels of a
// house, say), each with its own layers (structure, fluids, ...).
// Deleting a tab or a layer deletes what is on it, and what refers to
// that from elsewhere goes through the deletion flow as for any
// deletion.
#include "TabCommands.h"

#include <dp/Command.h>
#include <dp/CommandArgs.h>
#include <dp/Document.h>
#include <dp/Error.h>
#include <dp/Registry.h>
#include <dp/Session.h>

namespace dp {

namespace {

using json = nlohmann::json;

const json kString = {{"type", "string"}};
const json kBool = {{"type", "boolean"}};
const json kIndex = {{"type", "integer"}, {"minimum", 0}};

json schema(json properties, json requiredKeys = json::array())
{
    return {{"type", "object"},
            {"properties", std::move(properties)},
            {"required", std::move(requiredKeys)}};
}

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

/// A view command: it changes which tab or layer is current, a state
/// of the session rather than of the drawing, and needs no lease.
std::unique_ptr<SimpleCommand> view(std::string name, std::string what,
                                    json params, SimpleCommand::Function f)
{
    return std::make_unique<SimpleCommand>(
        std::move(name), std::move(what), std::move(params), false,
        std::move(f));
}

std::unique_ptr<SimpleCommand> edit(std::string name, std::string what,
                                    json params, SimpleCommand::Function f)
{
    return std::make_unique<SimpleCommand>(
        std::move(name), std::move(what), std::move(params), true,
        std::move(f));
}

} // namespace

// @impl 0f87-6b19-f781-1cd0
void addTabCommands(Registry &r)
{
    r.addCommand(view(
        "tab.list",
        "Lists the tabs, in their order, each with its layers top first, "
        "which tab is active and which layer of each is current",
        schema(json::object()), [](Session &s, const json &) {
            const Document &doc = s.document();
            json tabs = json::array();
            for (const Tab &t : doc.tabs())
                tabs.push_back(describeTab(doc, t));
            return json{{"activeTab", idToString(doc.activeTab())},
                        {"tabs", tabs}};
        }));
    r.addCommand(edit(
        "tab.create",
        "Adds a tab after the others, with one layer named Default, and "
        "makes it active; its name is TabN unless given",
        schema({{"name", kString}}), [](Session &s, const json &p) {
            Document &doc = s.document();
            Id id = doc.addTab(p.value("name", std::string()));
            doc.setActiveTab(id);
            return describeTab(doc, *doc.findTab(id));
        }));
    r.addCommand(edit(
        "tab.rename", "Renames a tab",
        schema({{"tab", kString}, {"name", kString}}, {"tab", "name"}),
        [](Session &s, const json &p) {
            Document &doc = s.document();
            Id id = tabArg(doc, required(p, "tab"));
            doc.renameTab(id, required(p, "name").get<std::string>());
            return describeTab(doc, *doc.findTab(id));
        }));
    r.addCommand(edit(
        "tab.move", "Moves a tab to a position, from 0",
        schema({{"tab", kString}, {"index", kIndex}}, {"tab", "index"}),
        [](Session &s, const json &p) {
            Document &doc = s.document();
            doc.moveTab(tabArg(doc, required(p, "tab")), indexArg(p));
            return json::object();
        }));
    // @impl 0f87-6b19-f781-1cd0
    r.addCommand(edit(
        "tab.delete",
        "Deletes a tab and everything on it; what refers to that from "
        "other tabs is resolved as by feature.delete (cascade, resolve). "
        "The last tab stays",
        schema({{"tab", kString},
                {"cascade", kBool},
                {"resolve", {{"type", "object"}}}},
               {"tab"}),
        [](Session &s, const json &p) {
            Document &doc = s.document();
            Id id = tabArg(doc, required(p, "tab"));
            if (doc.tabs().size() == 1)
                throw Error("last-tab", "a drawing keeps at least one tab");
            json result = deleteFeatures(doc, doc.featuresOnTab(id), p);
            // What the resolution cascaded into may be on this tab only.
            doc.removeTab(id);
            return result;
        }));
    r.addCommand(view(
        "tab.activate", "Makes a tab the active one",
        schema({{"tab", kString}}, {"tab"}), [](Session &s, const json &p) {
            Document &doc = s.document();
            Id id = tabArg(doc, required(p, "tab"));
            doc.setActiveTab(id);
            return describeTab(doc, *doc.findTab(id));
        }));

    // @impl 0f87-6b19-f781-c154
    r.addCommand(edit(
        "layer.create",
        "Adds a layer at the top of a tab's list (the active tab's by "
        "default) and makes it current; its name is LayerN unless given",
        schema({{"tab", kString}, {"name", kString}}),
        [](Session &s, const json &p) {
            Document &doc = s.document();
            Id tab = p.contains("tab") ? tabArg(doc, p.at("tab"))
                                       : doc.activeTab();
            Id id = doc.addLayer(tab, p.value("name", std::string()));
            doc.setCurrentLayer(id);
            return describeTab(doc, *doc.findTab(tab));
        }));
    r.addCommand(edit(
        "layer.rename", "Renames a layer",
        schema({{"layer", kString}, {"name", kString}}, {"layer", "name"}),
        [](Session &s, const json &p) {
            Document &doc = s.document();
            Id id = layerArg(doc, required(p, "layer"));
            doc.renameLayer(id, required(p, "name").get<std::string>());
            return describeTab(doc, *doc.tabOfLayer(id));
        }));
    r.addCommand(edit(
        "layer.move",
        "Moves a layer within its tab's list to a position, 0 the top",
        schema({{"layer", kString}, {"index", kIndex}},
               {"layer", "index"}),
        [](Session &s, const json &p) {
            Document &doc = s.document();
            Id id = layerArg(doc, required(p, "layer"));
            doc.moveLayer(id, indexArg(p));
            return describeTab(doc, *doc.tabOfLayer(id));
        }));
    // @impl 0f87-6b19-f781-1cd0
    r.addCommand(edit(
        "layer.setVisible",
        "Shows or hides a layer: a hidden layer's features are still "
        "solved, but not offered as inputs on the canvas",
        schema({{"layer", kString}, {"visible", kBool}},
               {"layer", "visible"}),
        [](Session &s, const json &p) {
            Document &doc = s.document();
            Id id = layerArg(doc, required(p, "layer"));
            doc.setLayerVisible(id, required(p, "visible").get<bool>());
            return describeTab(doc, *doc.tabOfLayer(id));
        }));
    // @impl 0f87-6b19-f781-1cd0
    r.addCommand(view(
        "layer.setCurrent",
        "Makes a layer the current one of its tab, the one new features "
        "go on, and its tab the active one",
        schema({{"layer", kString}}, {"layer"}),
        [](Session &s, const json &p) {
            Document &doc = s.document();
            Id id = layerArg(doc, required(p, "layer"));
            doc.setCurrentLayer(id);
            doc.setActiveTab(doc.tabOfLayer(id)->id);
            return describeTab(doc, *doc.tabOfLayer(id));
        }));
    // @impl 0f87-6b19-f781-1cd0
    r.addCommand(edit(
        "layer.delete",
        "Deletes a layer and its features; what refers to them from "
        "other layers is resolved as by feature.delete (cascade, "
        "resolve). A tab's last layer stays",
        schema({{"layer", kString},
                {"cascade", kBool},
                {"resolve", {{"type", "object"}}}},
               {"layer"}),
        [](Session &s, const json &p) {
            Document &doc = s.document();
            Id id = layerArg(doc, required(p, "layer"));
            if (doc.tabOfLayer(id)->layers.size() == 1)
                throw Error("last-layer", "a tab keeps at least one layer");
            json result = deleteFeatures(doc, doc.featuresOnLayer(id), p);
            doc.removeLayer(id);
            return result;
        }));
}

} // namespace dp
