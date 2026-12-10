#include <dp/Document.h>
#include <dp/Error.h>
#include <dp/Serializer.h>
#include <dp/Id.h>

namespace dp {

// @impl 0f87-6b19-659a-330f
nlohmann::json documentToJson(const Document &doc)
{
    nlohmann::json features = nlohmann::json::array();
    for (const auto &[id, f] : doc.features())
        features.push_back(featureToJson(f));
    return {{"format", "draftpad"},
            {"schema_version", kSchemaVersion},
            {"unit", doc.unit()},
            {"tabs", tabsToJson(doc)},
            {"activeTab", idToString(doc.activeTab())},
            {"features", features}};
}

// @impl 0f87-6b19-f781-c154
nlohmann::json tabsToJson(const Document &doc)
{
    nlohmann::json tabs = nlohmann::json::array();
    for (const Tab &t : doc.tabs()) {
        nlohmann::json layers = nlohmann::json::array();
        for (const Layer &l : t.layers)
            layers.push_back({{"id", idToString(l.id)},
                              {"name", l.name},
                              {"visible", l.visible}});
        tabs.push_back({{"id", idToString(t.id)},
                        {"name", t.name},
                        {"currentLayer", idToString(doc.currentLayer(t.id))},
                        {"layers", layers}});
    }
    return tabs;
}

namespace {

/// Reads the tabs of a file, and which tab and layers are current.
void tabsFromJson(Document &doc, const nlohmann::json &j)
{
    if (!j.contains("tabs"))
        return; // a file from before tabs: the default tab holds it all
    Tabs tabs;
    std::vector<Id> current;
    for (const nlohmann::json &tj : j.at("tabs")) {
        Tab t{idFromString(tj.at("id").get<std::string>()),
              tj.at("name").get<std::string>(), {}};
        for (const nlohmann::json &lj : tj.at("layers"))
            t.layers.push_back({idFromString(lj.at("id").get<std::string>()),
                                lj.at("name").get<std::string>(),
                                lj.value("visible", true)});
        if (t.layers.empty())
            throw Error("bad-file", "tab " + t.name + " has no layer");
        if (tj.contains("currentLayer"))
            current.push_back(
                idFromString(tj.at("currentLayer").get<std::string>()));
        tabs.push_back(std::move(t));
    }
    if (tabs.empty())
        throw Error("bad-file", "a drawing has at least one tab");
    doc.setTabs(std::move(tabs));
    for (Id l : current)
        if (doc.findLayer(l))
            doc.setCurrentLayer(l);
    if (j.contains("activeTab"))
        if (Id t = idFromString(j.at("activeTab").get<std::string>());
            doc.findTab(t))
            doc.setActiveTab(t);
}

} // namespace

void documentFromJson(Document &doc, const nlohmann::json &j)
{
    if (!j.is_object() || j.value("format", "") != "draftpad")
        throw Error("bad-file", "not a draftpad drawing");
    int version = j.value("schema_version", 0);
    if (version < 1 || version > kSchemaVersion)
        throw Error("unsupported-schema",
                    "unsupported schema version " +
                        std::to_string(version));
    doc.clear();
    try {
        doc.setUnit(j.value("unit", std::string(kDefaultUnit)));
        tabsFromJson(doc, j);
        // Added in file order, which is creation order, each one
        // checked against the ones before it.
        for (const nlohmann::json &fj :
             j.value("features", nlohmann::json::array()))
            doc.add(featureFromJson(fj));
    } catch (const nlohmann::json::exception &e) {
        doc.clear();
        throw Error("bad-file", std::string("invalid drawing: ") +
                                    e.what());
    } catch (const Error &e) {
        doc.clear();
        throw Error("bad-file", std::string("invalid drawing: ") +
                                    e.what());
    }
}

} // namespace dp
