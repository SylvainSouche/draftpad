/// @file Mcp.h
/// The Model Context Protocol, over a session's commands: each is a tool,
/// the drawing a resource. RpcServer carries its messages.
#pragma once

#include <dp/Session.h>

#include <nlohmann/json.hpp>

#include <optional>
#include <string>

namespace dp::mcp {

// @impl 0f87-6b30-e7c2-6c1e
/// Answers an MCP request; none when the method is not one of MCP's.
/// @throws RequestError when the request itself is wrong
std::optional<nlohmann::json> answer(Session &session,
                                     const std::string &method,
                                     const nlohmann::json &params,
                                     ClientId client);

/// A request that is wrong, with its JSON-RPC error code.
class RequestError : public std::runtime_error {
public:
    RequestError(int code, const std::string &message)
        : std::runtime_error(message), code_(code)
    {
    }
    int code() const { return code_; }

private:
    int code_;
};

} // namespace dp::mcp
