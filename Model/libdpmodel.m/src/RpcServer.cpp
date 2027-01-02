// JSON-RPC 2.0, a message a line: each command a method, the methods of
// MCP beside them.
#include "Mcp.h"

#include <dp/Error.h>
#include <dp/JsonText.h>
#include <dp/Registry.h>
#include <dp/RpcServer.h>
#include <dp/Session.h>

#include <istream>
#include <ostream>

namespace dp {

namespace {

using json = nlohmann::json;

// The error codes of JSON-RPC, and ours for a command that failed.
constexpr int kParseError = -32700;
constexpr int kInvalidRequest = -32600;
constexpr int kNoMethod = -32601;
constexpr int kInvalidParams = -32602;
constexpr int kInternalError = -32603;
constexpr int kCommandFailed = -32000;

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

std::string errorLine(const json &id, json error)
{
    return json{{"jsonrpc", "2.0"}, {"id", id}, {"error", std::move(error)}}
        .dump();
}

} // namespace

// @impl 0f87-6b19-659a-3363
std::string RpcServer::handle(const std::string &line)
{
    json request;
    try {
        request = parseJson(line);
    } catch (const Error &e) {
        return errorLine(nullptr, errorObject(kParseError, e.what()));
    }
    // Anything but an object, a batch too, is no request.
    if (!request.is_object() || !request.contains("method") ||
        !request["method"].is_string())
        return errorLine(request.is_object() ? request.value("id", json())
                                             : json(),
                         errorObject(kInvalidRequest, "invalid request"));
    const bool notification = !request.contains("id");
    const json id = request.value("id", json());
    const std::string method = request["method"];
    if (method.starts_with("notifications/"))
        return {};
    json error;
    try {
        json result = run(method, request.value("params", json::object()));
        return notification ? std::string()
                            : json{{"jsonrpc", "2.0"},
                                   {"id", id},
                                   {"result", std::move(result)}}
                                  .dump();
    } catch (const mcp::RequestError &e) {
        error = errorObject(e.code(), e.what());
    } catch (const Error &e) {
        error = errorObject(kCommandFailed, e.what(), errorData(e));
    } catch (const json::exception &e) { // a value of the wrong type
        error = errorObject(kInvalidParams, e.what());
    } catch (const std::exception &e) {
        error = errorObject(kInternalError, e.what());
    }
    return notification ? std::string() : errorLine(id, std::move(error));
}

json RpcServer::run(const std::string &method, const json &params)
{
    if (auto answer = mcp::answer(session_, method, params, client_))
        return *answer;
    if (!session_.registry().command(method))
        throw mcp::RequestError(kNoMethod, "no method " + method);
    return session_.execute(method, params, client_);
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
