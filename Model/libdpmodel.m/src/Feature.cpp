#include <dp/Error.h>
#include <dp/Feature.h>

namespace dp {

const char *roleName(Role role)
{
    switch (role) {
    case Role::Geometry:
        return "geometry";
    case Role::Constraint:
        return "constraint";
    case Role::Annotation:
        return "annotation";
    case Role::Guide:
        return "guide";
    }
    return "unknown";
}

nlohmann::json refToJson(const Ref &ref)
{
    if (ref.id == 0)
        return {{"frame", ref.vertex}};
    if (ref.vertex.empty())
        return idToString(ref.id);
    return {{"id", idToString(ref.id)}, {"vertex", ref.vertex}};
}

Ref refFromJson(const nlohmann::json &j)
{
    if (j.is_string())
        return Ref{idFromString(j.get<std::string>()), {}};
    if (j.is_object()) {
        if (j.contains("frame")) {
            std::string f = j.at("frame").get<std::string>();
            if (f != "origin" && f != "x-axis" && f != "y-axis")
                throw Error("bad-ref", "unknown frame element " + f);
            return Ref{0, f};
        }
        if (j.contains("id") && j.at("id").is_string()) {
            Ref r{idFromString(j.at("id").get<std::string>()), {}};
            if (j.contains("vertex"))
                r.vertex = j.at("vertex").get<std::string>();
            return r;
        }
    }
    throw Error("bad-ref", "not a reference: " + j.dump());
}

nlohmann::json featureToJson(const Feature &f)
{
    nlohmann::json refs = nlohmann::json::array();
    for (const Ref &r : f.refs)
        refs.push_back(refToJson(r));
    nlohmann::json j = {{"id", idToString(f.id)},
                        {"type", f.type},
                        {"params", f.params},
                        {"refs", refs}};
    if (f.anonymous)
        j["anonymous"] = true;
    else
        j["name"] = f.name;
    if (f.construction)
        j["construction"] = true;
    if (!f.active)
        j["active"] = false;
    if (f.hidden)
        j["hidden"] = true;
    if (f.layer != 0)
        j["layer"] = idToString(f.layer);
    if (!f.props.empty())
        j["props"] = f.props;
    if (!f.anchors.empty()) {
        nlohmann::json anchors = nlohmann::json::array();
        for (const Ref &r : f.anchors)
            anchors.push_back(refToJson(r));
        j["anchors"] = anchors;
    }
    return j;
}

Feature featureFromJson(const nlohmann::json &j)
{
    try {
        Feature f;
        f.id = idFromString(j.at("id").get<std::string>());
        f.type = j.at("type").get<std::string>();
        f.anonymous = j.value("anonymous", false);
        if (!f.anonymous)
            f.name = j.value("name", std::string());
        f.construction = j.value("construction", false);
        f.active = j.value("active", true);
        f.hidden = j.value("hidden", false);
        if (j.contains("layer"))
            f.layer = idFromString(j.at("layer").get<std::string>());
        f.params = j.value("params", std::vector<double>());
        for (const nlohmann::json &r :
             j.value("refs", nlohmann::json::array()))
            f.refs.push_back(refFromJson(r));
        f.props = j.value("props", nlohmann::json::object());
        for (const nlohmann::json &r :
             j.value("anchors", nlohmann::json::array()))
            f.anchors.push_back(refFromJson(r));
        return f;
    } catch (const nlohmann::json::exception &e) {
        throw Error("bad-feature", std::string("bad feature: ") +
                                       e.what());
    }
}

} // namespace dp
