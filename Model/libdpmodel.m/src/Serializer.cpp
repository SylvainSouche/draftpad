#include <dp/Document.h>
#include <dp/Error.h>
#include <dp/Serializer.h>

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
            {"features", features}};
}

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
        // Added in file order, which is creation order, each one
        // checked against the ones before it.
        for (const nlohmann::json &fj :
             j.value("features", nlohmann::json::array()))
            doc.add(featureFromJson(fj));
    } catch (const Error &e) {
        doc.clear();
        throw Error("bad-file", std::string("invalid drawing: ") +
                                    e.what());
    }
}

} // namespace dp
