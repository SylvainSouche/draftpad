#include <dp/Error.h>
#include <dp/Registry.h>
#include <dp/RpcServer.h>
#include <dp/Session.h>

#include <algorithm>
#include <istream>
#include <ostream>

namespace dp {

namespace {

using json = nlohmann::json;

/// The MCP protocol revision this server implements.
constexpr const char *kMcpVersion = "2025-06-18";

std::string toolName(std::string command)
{
    std::replace(command.begin(), command.end(), '.', '_');
    return command;
}

std::string commandName(const Session &s, const std::string &tool)
{
    for (const Command *c : s.registry().commands())
        if (toolName(c->name()) == tool)
            return c->name();
    return tool;
}

json errorObject(int code, const std::string &message, json data = {})
{
    json e = {{"code", code}, {"message", message}};
    if (!data.is_null())
        e["data"] = std::move(data);
    return e;
}

json errorData(const Error &e)
{
    json d = {{"code", e.code()}};
    if (!e.data().is_null())
        d["details"] = e.data();
    return d;
}

json toolsList(const Session &s)
{
    json tools = json::array();
    for (const Command *c : s.registry().commands())
        tools.push_back({{"name", toolName(c->name())},
                         {"description", c->description()},
                         {"inputSchema", c->inputSchema()}});
    return {{"tools", tools}};
}

json toolsCall(Session &s, const json &params, ClientId client)
{
    std::string name = commandName(s, params.at("name"));
    json args = params.value("arguments", json::object());
    try {
        json result = s.execute(name, args, client);
        return {{"content", {{{"type", "text"}, {"text", result.dump()}}}},
                {"structuredContent",
                 result.is_object() ? result : json{{"result", result}}},
                {"isError", false}};
    } catch (const Error &e) {
        json err = {{"error", e.code()}, {"message", e.what()}};
        if (!e.data().is_null())
            err["details"] = e.data();
        return {{"content", {{{"type", "text"}, {"text", err.dump()}}}},
                {"isError", true}};
    }
}

} // namespace

// @impl 0f87-6b19-659a-3363
std::string RpcServer::handle(const std::string &line)
{
    json request;
    try {
        request = json::parse(line);
    } catch (const json::exception &e) {
        return json{{"jsonrpc", "2.0"},
                    {"id", nullptr},
                    {"error", errorObject(-32700, e.what())}}
            .dump();
    }
    bool notification = !request.contains("id");
    json id = request.value("id", json());
    json response = {{"jsonrpc", "2.0"}, {"id", id}};
    try {
        if (!request.is_object() || !request.contains("method") ||
            !request.at("method").is_string()) {
            response["error"] = errorObject(-32600, "invalid request");
            return response.dump();
        }
        std::string method = request.at("method");
        json params = request.value("params", json::object());
        if (method == "initialize")
            response["result"] = {
                {"protocolVersion", kMcpVersion},
                {"capabilities", {{"tools", json::object()}}},
                {"serverInfo",
                 {{"name", "draftpad"}, {"version", "0.1.0"}}}};
        else if (method.starts_with("notifications/"))
            return {};
        else if (method == "ping")
            response["result"] = json::object();
        else if (method == "tools/list")
            response["result"] = toolsList(session_);
        else if (method == "tools/call")
            response["result"] = toolsCall(session_, params, client_);
        else if (!session_.registry().command(method))
            response["error"] = errorObject(-32601,
                                            "no method " + method);
        else
            response["result"] = session_.execute(method, params, client_);
    } catch (const Error &e) {
        response["error"] = errorObject(-32000, e.what(), errorData(e));
    } catch (const std::exception &e) {
        response["error"] = errorObject(-32603, e.what());
    }
    if (notification)
        return {};
    return response.dump();
}

RpcServer::RpcServer(Session &session)
    : session_(session), client_(session.connect())
{
}

std::vector<std::string> RpcServer::notifications()
{
    std::vector<std::string> lines;
    for (const json &n : session_.takeNotifications(client_))
        lines.push_back(n.dump());
    return lines;
}

RpcServer::~RpcServer() { session_.disconnect(client_); }

void RpcServer::serve(std::istream &in, std::ostream &out)
{
    std::string line;
    while (std::getline(in, line)) {
        if (line.find_first_not_of(" \t\r") == std::string::npos)
            continue;
        std::string reply = handle(line);
        if (!reply.empty())
            out << reply << '\n';
        for (const std::string &n : notifications())
            out << n << '\n';
        out << std::flush;
    }
}

} // namespace dp
