// The Model Context Protocol: what a client is told at the start, the
// commands as tools, the drawing as a resource.
#include "Mcp.h"

#include <dp/Command.h>
#include <dp/Document.h>
#include <dp/Error.h>
#include <dp/JsonText.h>
#include <dp/Registry.h>
#include <dp/Serializer.h>

#include <algorithm>
#include <array>

namespace dp::mcp {

namespace {

using json = nlohmann::json;

constexpr int kInvalidParams = -32602;
constexpr int kNoResource = -32002;

/// The revisions served, the latest first: the one a client asks for if
/// it is there, else the latest.
constexpr std::array<const char *, 2> kVersions = {"2025-06-18",
                                                   "2024-11-05"};

constexpr const char *kDrawing = "draftpad://drawing";
constexpr const char *kTypes = "draftpad://types";

/// What an agent is to know before its first call.
constexpr const char *kInstructions =
    "draftpad is a 2D parametric CAD program. Lengths are in the drawing's "
    "unit (document_info), y goes up, angles are in degrees, "
    "counterclockwise; a value may be a text with its unit, \"2 in\".\n"
    "Geometry is made with feature_create and the geometry_ tools, from "
    "points; constraints, features too, then hold it: give a dimension "
    "rather than compute coordinates. types_list tells the types, "
    "feature_list what is there. Features are given by id or name.\n"
    "Each change is solved at once and is one undo step (edit_undo); "
    "script_run makes several changes one step, and is best for "
    "repetitive work.\n"
    "Changing the drawing needs its lease, taken for you when it is free. "
    "To work on several changes, take it with lease_request and give it "
    "back with lease_release; as a servant you work on a branch, and "
    "lease_commit hands it over.\n"
    "When the drawing is open in a window, the view_, selection_ and "
    "tool_ tools act on it: view_image shows what the user sees. Changing "
    "the window needs a lease of scope gui or both.";

std::string toolName(std::string command)
{
    std::replace(command.begin(), command.end(), '.', '_');
    return command;
}

const Command *commandOf(const Session &s, const std::string &tool)
{
    for (const Command *c : s.registry().commands())
        if (toolName(c->name()) == tool || c->name() == tool)
            return c;
    return nullptr;
}

/// A text parameter of a request.
std::string textParam(const json &params, const char *key)
{
    if (!params.is_object() || !params.contains(key) ||
        !params[key].is_string())
        throw RequestError(kInvalidParams,
                           std::string("params.") + key + " is missing");
    return params[key];
}

json initialize(const json &params)
{
    const std::string asked =
        params.is_object() && params.contains("protocolVersion") &&
                params["protocolVersion"].is_string()
            ? params["protocolVersion"].get<std::string>()
            : "";
    const bool known = std::find(kVersions.begin(), kVersions.end(),
                                 asked) != kVersions.end();
    return {{"protocolVersion", known ? asked : kVersions.front()},
            {"capabilities",
             {{"tools", json::object()}, {"resources", json::object()}}},
            {"serverInfo",
             {{"name", "draftpad"},
              {"title", "draftpad, 2D parametric CAD"},
              {"version", "0.1.0"}}},
            {"instructions", kInstructions}};
}

// --- tools -----------------------------------------------------------

/// What a client is told a tool does, to ask the user or not. The world
/// of a drawing is closed.
json annotations(Access access)
{
    json a = {{"readOnlyHint", access == Access::Reads},
              {"openWorldHint", false}};
    if (access != Access::Reads)
        a["destructiveHint"] = access != Access::Adds;
    return a;
}

json toolsList(const Session &s)
{
    json tools = json::array();
    for (const Command *c : s.registry().commands())
        tools.push_back({{"name", toolName(c->name())},
                         {"description", c->description()},
                         {"inputSchema", c->inputSchema()},
                         {"annotations", annotations(c->access())}});
    return {{"tools", tools}};
}

/// A result as content: its picture, if it has one, then the rest.
json resultContent(json result)
{
    json content = json::array();
    if (result.is_object() && result.contains("image")) {
        json picture = std::move(result["image"]);
        picture["type"] = "image";
        content.push_back(std::move(picture));
        result.erase("image");
    }
    content.push_back({{"type", "text"}, {"text", textOf(result)}});
    return {{"content", content},
            {"structuredContent",
             result.is_object() ? result : json{{"result", result}}},
            {"isError", false}};
}

json toolsCall(Session &s, const json &params, ClientId client)
{
    const std::string tool = textParam(params, "name");
    const Command *c = commandOf(s, tool);
    if (!c)
        throw RequestError(kInvalidParams, "no tool " + tool);
    json err;
    try {
        return resultContent(s.execute(
            c->name(), params.value("arguments", json::object()), client));
    } catch (const Error &e) {
        err = {{"error", e.code()}, {"message", e.what()}};
        if (!e.data().is_null())
            err["details"] = e.data();
    } catch (const json::exception &e) { // a value of the wrong type
        err = {{"error", "bad-params"}, {"message", e.what()}};
    }
    return {{"content", {{{"type", "text"}, {"text", textOf(err)}}}},
            {"isError", true}};
}

// --- resources -------------------------------------------------------

json resourcesList()
{
    return {{"resources",
             {{{"uri", kDrawing},
               {"name", "drawing"},
               {"description", "The drawing, as its file has it"},
               {"mimeType", "application/json"}},
              {{"uri", kTypes},
               {"name", "types"},
               {"description", "The feature types, and what each is"},
               {"mimeType", "application/json"}}}}};
}

json resourcesRead(Session &s, const json &params, ClientId client)
{
    const std::string uri = textParam(params, "uri");
    std::string text;
    if (uri == kDrawing)
        text = textOf(s.drawingOf(client), 1);
    else if (uri == kTypes)
        text = textOf(s.execute("types.list", json::object(), client), 1);
    else
        throw RequestError(kNoResource, "no resource " + uri);
    return {{"contents",
             {{{"uri", uri},
               {"mimeType", "application/json"},
               {"text", std::move(text)}}}}};
}

} // namespace

// @impl 0f87-6b19-659a-3363
std::optional<json> answer(Session &s, const std::string &method,
                           const json &params, ClientId client)
{
    if (method == "initialize")
        return initialize(params);
    if (method == "ping")
        return json::object();
    if (method == "tools/list")
        return toolsList(s);
    if (method == "tools/call")
        return toolsCall(s, params, client);
    if (method == "resources/list")
        return resourcesList();
    if (method == "resources/read")
        return resourcesRead(s, params, client);
    if (method == "resources/templates/list")
        return json{{"resourceTemplates", json::array()}};
    return std::nullopt;
}

} // namespace dp::mcp
