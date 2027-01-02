// Drawings as JSON, older formats read too.
#include <dp/Document.h>
#include <dp/Error.h>
#include <dp/Serializer.h>
#include <dp/Id.h>

#include <map>
#include <set>
#include <vector>

namespace dp {

// @impl 0f87-6b19-659a-330f
nlohmann::json documentToJson(const Document &doc)
{
    nlohmann::json features = nlohmann::json::array();
    for (const auto &[id, f] : doc.features())
        features.push_back(featureToJson(f));
    nlohmann::json j = {{"format", "draftpad"},
                        {"schema_version", kSchemaVersion},
                        {"unit", doc.unit()},
                        {"tabs", tabsToJson(doc)},
                        {"activeTab", idToString(doc.activeTab())},
                        {"features", features}};
    // @impl 0f87-6b1c-3f2d-be22
    // A copy of each symbol in use, so that it opens anywhere.
    nlohmann::json symbols = nlohmann::json::object();
    for (const std::string &key : doc.usedSymbols())
        if (auto it = doc.symbols().find(key); it != doc.symbols().end())
            symbols[key] = it->second;
    if (!symbols.empty())
        j["symbols"] = symbols;
    return j;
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
    const auto format = j.is_object() ? j.find("format") : j.end();
    if (format == j.end() || *format != "draftpad")
        throw Error("bad-file", "not a draftpad drawing");
    const auto number = j.find("schema_version");
    const int version = number != j.end() && number->is_number_integer()
                            ? number->get<int>()
                            : 0;
    if (version < 1 || version > kSchemaVersion)
        throw Error("unsupported-schema",
                    "unsupported schema version " +
                        std::to_string(version));
    doc.clear();
    try {
        doc.setUnit(j.value("unit", std::string(kDefaultUnit)));
        tabsFromJson(doc, j);
        // @impl 0f87-6b1c-3f2d-be22
        const nlohmann::json symbols =
            j.value("symbols", nlohmann::json::object());
        for (const auto &[key, svg] : symbols.items())
            doc.defineSymbol(key, svg.get<std::string>());
        // @impl 0f87-6b23-d30e-72b4
        // Added in file order, which is creation order, but after what
        // it uses: an input may have been replaced by a newer one.
        std::map<Id, Feature> left;
        std::vector<Id> order;
        for (const nlohmann::json &fj :
             j.value("features", nlohmann::json::array())) {
            Feature f = featureFromJson(fj);
            if (left.count(f.id))
                throw Error("duplicate-id", "identifier already used: " +
                                                idToString(f.id));
            order.push_back(f.id);
            left.emplace(f.id, std::move(f));
        }
        for (Id first : order) {
            std::vector<Id> stack{first};
            std::set<Id> waiting; // in a cycle, refused by add()
            while (!stack.empty()) {
                const Id id = stack.back();
                auto it = left.find(id);
                if (it == left.end()) {
                    stack.pop_back();
                    continue;
                }
                if (waiting.insert(id).second) {
                    for (const auto *refs :
                         {&it->second.refs, &it->second.anchors})
                        for (const Ref &r : *refs)
                            if (left.count(r.id))
                                stack.push_back(r.id);
                    if (stack.back() != id)
                        continue;
                }
                stack.pop_back();
                doc.add(std::move(it->second));
                left.erase(it);
            }
        }
        for (const std::string &key : doc.usedSymbols())
            if (!doc.symbols().count(key))
                throw Error("bad-file", "symbol " + key + " is used and "
                                        "not in the file");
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
