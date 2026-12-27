// Serving where only stdio can be, on Windows: an agent starts dpserver
// and talks to it on its standard input and output. The local socket and
// the network listener are POSIX code (poll, Unix sockets, permissions)
// not yet ported: asked for, they say so.
#ifdef _WIN32

#include <dp/Error.h>
#include <dp/LocalServer.h>
#include <dp/Relay.h>
#include <dp/RpcServer.h>
#include <dp/Session.h>

// @impl 0f87-6b1a-6395-9921
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>

namespace dp {

struct LocalServer::Impl {
    std::unique_ptr<RpcServer> rpc;
};

std::string LocalServer::readToken(const std::string &path)
{
    std::ifstream in(path);
    if (!in)
        throw Error("bad-token", "cannot read " + path);
    std::stringstream ss;
    ss << in.rdbuf();
    std::string token = ss.str();
    auto end = token.find_last_not_of(" \t\r\n");
    token.erase(end == std::string::npos ? 0 : end + 1);
    token.erase(0, token.find_first_not_of(" \t\r\n"));
    return token;
}

std::string LocalServer::defaultSocketPath()
{
    throw Error("unsupported",
                "the local socket is not available on Windows yet");
}

LocalServer::LocalServer(Session &session,
                         std::optional<std::string> socketPath, bool stdio,
                         std::optional<NetworkConfig> network)
    : session_(session), stdio_(stdio), impl_(std::make_unique<Impl>())
{
    if (socketPath || network)
        throw Error("unsupported", "the local socket and the network "
                                   "listener are not available on "
                                   "Windows yet; use stdio");
    if (stdio)
        impl_->rpc = std::make_unique<RpcServer>(session_);
}

LocalServer::~LocalServer() = default;

void LocalServer::stop() { stopping_ = true; }

void LocalServer::run()
{
    while (step(250)) {
    }
}

bool LocalServer::step(int)
{
    if (stopping_ || !impl_->rpc)
        return false;
    std::string line;
    if (!std::getline(std::cin, line))
        return false;
    if (!line.empty() && line.back() == '\r')
        line.pop_back();
    std::string answer = impl_->rpc->handle(line);
    if (!answer.empty())
        std::cout << answer << '\n';
    for (const std::string &n : impl_->rpc->notifications())
        std::cout << n << '\n';
    std::cout.flush();
    return !stopping_;
}

std::vector<std::string> liveSockets() { return {}; }

void relay(const std::string &, int, int)
{
    throw Error("unsupported",
                "the local socket is not available on Windows yet");
}

} // namespace dp

#endif // _WIN32
