// Features and references to them, to JSON and back.
#include <dp/Error.h>
#include <dp/Feature.h>
#include <dp/Units.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <set>

namespace dp {

const std::vector<std::string> &attributeTypes()
{
    static const std::vector<std::string> types = {
        "integer", "real", "length", "angle", "boolean", "text"};
    return types;
}

namespace {

std::string lower(std::string s)
{
    for (char &c : s)
        c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string trimmed(const std::string &s)
{
    std::size_t a = s.find_first_not_of(" \t");
    if (a == std::string::npos)
        return {};
    return s.substr(a, s.find_last_not_of(" \t") - a + 1);
}

} // namespace

nlohmann::json attributeValue(const nlohmann::json &value,
                              const std::string &type,
                              const std::string &drawingUnit)
{
    const auto &types = attributeTypes();
    if (std::find(types.begin(), types.end(), type) == types.end())
        throw Error("bad-value", "unknown attribute type '" + type + "'");
    auto bad = [&]() {
        return Error("bad-value", "not a" +
                                      std::string(type == "integer"
                                                      ? "n "
                                                      : " ") +
                                      type + ": " + value.dump());
    };
    if (type == "text") {
        if (value.is_string())
            return value;
        if (value.is_null())
            return "";
        return value.dump();
    }
    if (type == "boolean") {
        if (value.is_boolean())
            return value;
        if (value.is_number())
            return value.get<double>() != 0;
        if (value.is_string()) {
            std::string t = lower(trimmed(value.get<std::string>()));
            if (t == "true" || t == "yes" || t == "1")
                return true;
            if (t == "false" || t == "no" || t == "0")
                return false;
        }
        throw bad();
    }
    double v = 0;
    if (value.is_number()) {
        v = value.get<double>();
    } else if (value.is_string()) {
        ValueKind kind = type == "length"  ? ValueKind::Length
                         : type == "angle" ? ValueKind::Angle
                                           : ValueKind::Scalar;
        try {
            v = parseValue(trimmed(value.get<std::string>()), kind,
                           drawingUnit);
        } catch (const Error &e) {
            if (e.code() == "unknown-unit")
                throw;
            throw bad();
        }
    } else {
        throw bad();
    }
    if (!std::isfinite(v))
        throw bad();
    if (type == "integer") {
        if (v != std::floor(v) ||
            std::abs(v) > double(std::numeric_limits<std::int64_t>::max()))
            throw bad();
        return std::int64_t(v);
    }
    return v;
}

void checkStyle(const nlohmann::json &style)
{
    auto bad = [](const std::string &what) {
        return Error("bad-style", what);
    };
    if (!style.is_object())
        throw bad("a style is an object");
    static const std::set<std::string> lines = {
        "solid", "dash", "dot", "dash-dot", "dash-dot-dot"};
    static const std::set<std::string> points = {
        "cross", "plus", "dot", "big-dot", "circle", "square", "svg"};
    auto key = [&](const nlohmann::json &v, const std::string &what) {
        if (!v.is_string() || v.get<std::string>().empty())
            throw bad(what + " is a symbol's key");
    };
    auto oneOf = [&](const nlohmann::json &v, const std::set<std::string> &in,
                     const std::string &key) {
        if (!v.is_string() || !in.count(v.get<std::string>()))
            throw bad("unknown " + key + " " + v.dump());
    };
    auto within = [&](const nlohmann::json &v, double lo, double hi,
                      const std::string &key) {
        if (!v.is_number() || !(v.get<double>() >= lo) ||
            !(v.get<double>() <= hi))
            throw bad(key + " is a number from " + std::to_string(lo) +
                      " to " + std::to_string(hi));
    };
    for (const auto &[k, v] : style.items()) {
        if (k == "color") {
            const std::string c = v.is_string() ? v.get<std::string>() : "";
            const bool ok =
                c.size() == 7 && c[0] == '#' &&
                std::all_of(c.begin() + 1, c.end(), [](char x) {
                    return std::isxdigit(static_cast<unsigned char>(x)) != 0;
                });
            if (!ok)
                throw bad("a color is \"#rrggbb\": " + v.dump());
        } else if (k == "line") {
            oneOf(v, lines, "line");
        } else if (k == "point") {
            oneOf(v, points, "point symbol");
        } else if (k == "width") {
            within(v, 0.25, 20, "width");
        } else if (k == "size") {
            within(v, 1, 400, "size");
        } else if (k == "marker") {
            key(v, "a marker");
        } else if (k == "annotation") {
            // @impl 0f87-6b1c-3f2d-be22
            if (!v.is_object() || !v.contains("symbol"))
                throw bad("a marker annotation has a symbol");
            for (const auto &[ak, av] : v.items()) {
                if (ak == "symbol") {
                    key(av, "an annotation's symbol");
                } else if (ak == "offset") {
                    if (!av.is_array() || av.size() != 2 ||
                        !av[0].is_number() || !av[1].is_number())
                        throw bad("an annotation's offset is [x, y]");
                } else if (ak == "unit") {
                    if (av != "px" && av != "drawing")
                        throw bad("an annotation's unit is px or drawing");
                } else if (ak == "size") {
                    if (!av.is_number() || !(av.get<double>() > 0) ||
                        !std::isfinite(av.get<double>()))
                        throw bad("an annotation's size is positive");
                } else if (ak == "leader") {
                    if (!av.is_boolean())
                        throw bad("an annotation's leader is true or "
                                  "false");
                } else {
                    throw bad("unknown annotation setting '" + ak + "'");
                }
            }
        } else {
            throw bad("unknown style setting '" + k + "'");
        }
    }
    if (style.value("point", "") == "svg" && !style.contains("marker"))
        throw bad("a point drawn as a symbol names its marker");
}

std::vector<std::string> symbolKeys(const nlohmann::json &style)
{
    std::vector<std::string> keys;
    if (!style.is_object())
        return keys;
    if (style.contains("marker") && style["marker"].is_string())
        keys.push_back(style["marker"]);
    if (style.contains("annotation") && style["annotation"].is_object() &&
        style["annotation"].contains("symbol") &&
        style["annotation"]["symbol"].is_string())
        keys.push_back(style["annotation"]["symbol"]);
    return keys;
}

const Attribute *Feature::attribute(const std::string &n) const
{
    for (const Attribute &a : attributes)
        if (a.name == n)
            return &a;
    return nullptr;
}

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
    if (!f.attributes.empty()) {
        nlohmann::json attributes = nlohmann::json::array();
        for (const Attribute &a : f.attributes)
            attributes.push_back(
                {{"name", a.name}, {"type", a.type}, {"value", a.value}});
        j["attributes"] = attributes;
    }
    if (!f.style.empty())
        j["style"] = f.style;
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
        // Attributes as saved: checked, not converted.
        const auto &types = attributeTypes();
        for (const nlohmann::json &a :
             j.value("attributes", nlohmann::json::array())) {
            Attribute at{a.at("name").get<std::string>(),
                         a.at("type").get<std::string>(), a.at("value")};
            const bool known = std::find(types.begin(), types.end(),
                                         at.type) != types.end();
            const nlohmann::json &v = at.value;
            const bool fits =
                at.type == "text"      ? v.is_string()
                : at.type == "boolean" ? v.is_boolean()
                : at.type == "integer" ? v.is_number_integer()
                                       : v.is_number();
            if (at.name.empty() || !known || !fits ||
                f.attribute(at.name))
                throw Error("bad-feature", "bad attribute " + a.dump());
            f.attributes.push_back(std::move(at));
        }
        f.style = j.value("style", nlohmann::json::object());
        try {
            checkStyle(f.style);
        } catch (const Error &e) {
            throw Error("bad-feature", e.what());
        }
        return f;
    } catch (const nlohmann::json::exception &e) {
        throw Error("bad-feature", std::string("bad feature: ") +
                                       e.what());
    }
}

} // namespace dp
