/// @file RpcServer.h
/// The server protocol: JSON-RPC 2.0, MCP-compatible.
#pragma once

#include <dp/Export.h>
#include <dp/Session.h>

#include <iosfwd>
#include <string>
#include <vector>

namespace dp {

class Session;

/// Serves a session's commands over JSON-RPC 2.0, one message per line.
///
/// Every command is a method of its own name. The MCP methods are served
/// too (initialize, ping, tools/, resources/), each command being a tool
/// whose name has its dots turned into underscores, so that an MCP client
/// can start the server and drive it over stdio.
class DP_API RpcServer {
public:
    /// A server for a session, as a new client of it.
    explicit RpcServer(Session &session);
    /// Forgets the client: its lease and its branch.
    ~RpcServer();
    /// The client this server is.
    ClientId client() const { return client_; }

    /// Handles one message.
    /// @return the response line, or empty for a notification
    std::string handle(const std::string &line);

    /// The notifications waiting for this client, as lines.
    std::vector<std::string> notifications();
    /// Serves messages read from in until it ends, answering on out.
    void serve(std::istream &in, std::ostream &out);

private:
    /// Runs a method: MCP's, or a command. Throws what it throws.
    nlohmann::json run(const std::string &method,
                       const nlohmann::json &params);

    Session &session_;
    ClientId client_;
};

} // namespace dp
