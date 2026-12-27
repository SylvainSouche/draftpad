// Describing the parameters of commands, and checking their names.
#include <dp/Error.h>
#include <dp/Schema.h>

// @impl 0f87-6b30-e7c2-871c
namespace dp::schema {

namespace {

json typed(const char *type, const std::string &what)
{
    return {{"type", type}, {"description", what}};
}

/// The names a schema has, for a message.
std::string namesIn(const json &properties)
{
    std::string names;
    for (const auto &[key, value] : properties.items())
        names += (names.empty() ? "" : ", ") + key;
    return names;
}

} // namespace

json object(json properties, std::vector<std::string> required)
{
    return {{"type", "object"},
            {"properties", std::move(properties)},
            {"required", std::move(required)},
            {"additionalProperties", false}};
}

json text(const std::string &what) { return typed("string", what); }

json flag(const std::string &what) { return typed("boolean", what); }

json number(const std::string &what) { return typed("number", what); }

json index(const std::string &what)
{
    json j = typed("integer", what);
    j["minimum"] = 0;
    return j;
}

json value(const std::string &what)
{
    return {{"type", {"number", "string"}}, {"description", what}};
}

json position(const std::string &what)
{
    return {{"type", "array"},
            {"items", {{"type", {"number", "string"}}}},
            {"minItems", 2},
            {"maxItems", 2},
            {"description", what}};
}

json oneOf(const std::vector<std::string> &values, const std::string &what)
{
    json j = typed("string", what);
    j["enum"] = values;
    return j;
}

json list(json items, const std::string &what)
{
    json j = typed("array", what);
    j["items"] = std::move(items);
    return j;
}

json mapping(const std::string &what) { return typed("object", what); }

json any(const std::string &what) { return {{"description", what}}; }

json feature(const std::string &what)
{
    return text(what + ", by its id or its name");
}

json features(const std::string &what)
{
    return list({{"type", "string"}}, what + ", by their ids or names");
}

json input(const std::string &what)
{
    return any(what + ": a feature by id or name, a vertex such as "
                      "\"end(Line1)\", or {\"frame\": \"origin\", \"x-axis\" "
                      "or \"y-axis\"}");
}

json cascade()
{
    return flag("Whether what depends on what is deleted is deleted too");
}

json resolve()
{
    return mapping("What becomes of each feature that depends on what is "
                   "deleted, by its id: {delete: true}, {refs: [...]} (all "
                   "its new inputs) or {replace: {old: new}}");
}

void check(const std::string &command, const json &schema,
           const json &params)
{
    if (!schema.is_object() || !schema.contains("properties"))
        return;
    const json &known = schema["properties"];
    // Only a schema that says so refuses others: a plugin's may not.
    if (schema.value("additionalProperties", json(true)) == false)
        for (const auto &[key, value] : params.items())
            if (!known.contains(key))
                throw Error("bad-params",
                            command + " has no parameter '" + key + "'" +
                                (known.empty() ? "; it takes none"
                                               : "; it takes " +
                                                     namesIn(known)));
    const json required = schema.value("required", json::array());
    for (const json &key : required)
        if (!params.contains(key.get<std::string>()))
            throw Error("bad-params", command + ": missing parameter '" +
                                          key.get<std::string>() + "'");
}

} // namespace dp::schema
