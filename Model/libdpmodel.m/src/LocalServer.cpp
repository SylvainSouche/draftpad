// Serving a session to several clients: stdin and stdout, a local socket,
// the network with TLS. One thread, one poll, a request at a time.
#ifndef _WIN32

#include "Sockets.h"

#include <dp/Error.h>
#include <dp/JsonText.h>
#include <dp/LocalServer.h>
#include <dp/RpcServer.h>
#include <dp/Session.h>

#include <nlohmann/json.hpp>

#include <cerrno>
#include <chrono>
#include <cstring>
#include <fstream>
#include <list>
#include <regex>
#include <sstream>
#include <vector>

#include <openssl/crypto.h>
#include <openssl/err.h>
#include <openssl/ssl.h>

#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

namespace dp {

using namespace sockets;

namespace {

constexpr std::size_t kMaxLine = 16u << 20; // a message, at most
// A network client that has not given the token yet: what it may send, how
// long it may take, and how many there may be.
constexpr std::size_t kMaxGreeting = 4096;
constexpr std::chrono::seconds kGreetingTime{10};
constexpr int kMaxStrangers = 16;

} // namespace

/// One client connection: its descriptors, its buffers and its server.
/// A network one has its TLS state, and no server until it has given
/// the token.
struct Connection {
    int in = -1, out = -1;
    bool socket = false;
    bool closing = false;  ///< gone: drop it
    bool draining = false; ///< read no more; drop it once answered
    std::string input, output;
    std::unique_ptr<RpcServer> rpc;
    SSL *ssl = nullptr;
    bool wantWrite = false; ///< TLS needs to write before going on
    std::chrono::steady_clock::time_point since; ///< joined, by the network

    /// Whether it has still to give the token.
    bool isStranger() const { return ssl && !rpc; }
};

struct LocalServer::Impl {
    std::list<Connection> connections;
    bool stdioOpen = false;
    SSL_CTX *tls = nullptr;
    std::string token;

    ~Impl()
    {
        if (tls)
            SSL_CTX_free(tls);
    }

    void acceptTcp(int listening);
    /// Drops the clients that took too long to give the token, and the
    /// first of them when there are too many.
    void dropStrangers();
    void acceptLocal(int listening, Session &session);
    static std::vector<pollfd> waitsOf(const Connection &c);
    /// Reads or writes what a connection is ready for, and answers it.
    void serve(const pollfd &ready, Connection &c, Session &session);
    /// Answers the whole lines a connection has sent.
    void answer(Connection &c, Session &session);
    /// Sends what is to be told, and drops the connections that ended.
    void finish();
    void end(Connection &c);
};

namespace {

/// The TLS context of network access: TLS 1.2 at least, with the
/// server's certificate and key.
SSL_CTX *tlsContext(const NetworkConfig &n)
{
    SSL_CTX *ctx = SSL_CTX_new(TLS_server_method());
    if (!ctx)
        throw Error("bad-tls", "cannot create a TLS context");
    SSL_CTX_set_min_proto_version(ctx, TLS1_2_VERSION);
    SSL_CTX_set_mode(ctx, SSL_MODE_ENABLE_PARTIAL_WRITE |
                              SSL_MODE_ACCEPT_MOVING_WRITE_BUFFER);
    if (SSL_CTX_use_certificate_chain_file(ctx, n.certFile.c_str()) != 1 ||
        SSL_CTX_use_PrivateKey_file(ctx, n.keyFile.c_str(),
                                    SSL_FILETYPE_PEM) != 1 ||
        SSL_CTX_check_private_key(ctx) != 1) {
        char err[256];
        ERR_error_string_n(ERR_get_error(), err, sizeof err);
        ERR_clear_error();
        SSL_CTX_free(ctx);
        throw Error("bad-tls", std::string("certificate or key: ") + err);
    }
    return ctx;
}

/// The answer to a network client before it has authenticated: the
/// token, or a refusal that ends the connection. A browser's request
/// (HTTP, with its Origin) is refused outright.
std::string authenticate(Connection &c, const std::string &line,
                         const std::string &token, Session &session)
{
    static const std::regex http("^[A-Z]+ \\S+ HTTP/\\d");
    if (std::regex_search(line, http)) {
        c.draining = true;
        return "HTTP/1.1 403 Forbidden\r\nContent-Length: 0\r\n"
               "Connection: close\r\n\r";
    }
    nlohmann::json id = nullptr;
    std::string given;
    try {
        nlohmann::json m = parseJson(line);
        id = m.value("id", nlohmann::json());
        if (m.value("method", "") == "session.authenticate")
            given = m.at("params").at("token").get<std::string>();
    } catch (const std::exception &) {
    }
    if (!given.empty() && given.size() == token.size() &&
        CRYPTO_memcmp(given.data(), token.data(), token.size()) == 0) {
        c.rpc = std::make_unique<RpcServer>(session);
        return nlohmann::json{{"jsonrpc", "2.0"},
                              {"id", id},
                              {"result", {{"authenticated", true}}}}
            .dump();
    }
    c.draining = true;
    return nlohmann::json{
        {"jsonrpc", "2.0"},
        {"id", id},
        {"error",
         {{"code", -32000},
          {"message", "session.authenticate with the token comes first"},
          {"data", {{"code", "unauthorized"}}}}}}
        .dump();
}

} // namespace

std::string LocalServer::readToken(const std::string &path)
{
    struct stat st;
    if (stat(path.c_str(), &st) != 0)
        throw Error("bad-token", "cannot read " + path);
    if ((st.st_mode & 077) != 0 || st.st_uid != geteuid())
        throw Error("bad-token", path + " must be the user's and closed "
                                        "to others");
    std::ifstream in(path);
    std::stringstream ss;
    ss << in.rdbuf();
    std::string token = ss.str();
    auto end = token.find_last_not_of(" \t\r\n");
    token.erase(end == std::string::npos ? 0 : end + 1);
    token.erase(0, token.find_first_not_of(" \t\r\n"));
    if (token.size() < 16)
        throw Error("bad-token", "a token has 16 characters at least");
    return token;
}

std::string LocalServer::defaultSocketPath()
{
    const std::string dir = defaultDirectory();
    if (mkdir(dir.c_str(), 0700) != 0 && errno != EEXIST)
        throw Error("bad-socket-dir", "cannot create " + dir);
    return dir + "/" + std::to_string(getpid()) + ".sock";
}

// @impl 0f87-6b19-975f-282f
LocalServer::LocalServer(Session &session,
                         std::optional<std::string> socketPath, bool stdio,
                         std::optional<NetworkConfig> network)
    : session_(session), stdio_(stdio), impl_(std::make_unique<Impl>())
{
    if (pipe(wake_) != 0)
        throw Error("socket-failed", "cannot create a pipe");
    nonBlocking(wake_[0]);
    nonBlocking(wake_[1]);
    // @impl 0f87-6b19-a4b8-4fd2
    if (network) {
        if (network->token.size() < 16)
            throw Error("bad-token", "a token has 16 characters at least");
        impl_->tls = tlsContext(*network);
        impl_->token = network->token;
        tcp_ = listenTcp(network->host, network->port);
        nonBlocking(tcp_);
        address_ = network->host + ":" + boundPort(tcp_);
    }
    if (stdio) {
        Connection c;
        c.in = 0;
        c.out = 1;
        c.rpc = std::make_unique<RpcServer>(session_);
        impl_->connections.push_back(std::move(c));
        impl_->stdioOpen = true;
    }
    if (socketPath) {
        listen_ = listenLocal(*socketPath);
        nonBlocking(listen_);
        path_ = *socketPath;
    }
}

LocalServer::~LocalServer()
{
    for (Connection &c : impl_->connections)
        impl_->end(c);
    impl_->connections.clear();
    if (tcp_ >= 0)
        close(tcp_);
    if (listen_ >= 0) {
        close(listen_);
        unlink(path_.c_str());
    }
    close(wake_[0]);
    close(wake_[1]);
}

void LocalServer::stop()
{
    stopping_ = true;
    char b = 0;
    [[maybe_unused]] auto n = write(wake_[1], &b, 1);
}

void LocalServer::run()
{
    while (step(250)) {
    }
}

namespace {

/// Whether a TLS call that did not go through only has to wait; ends the
/// connection when it failed.
void afterTls(Connection &c, int result)
{
    const int e = SSL_get_error(c.ssl, result);
    if (e == SSL_ERROR_WANT_WRITE)
        c.wantWrite = true;
    else if (e != SSL_ERROR_WANT_READ)
        c.closing = true;
    ERR_clear_error();
}

/// Reads what a TLS client sent, which also runs the handshake. Returns
/// whether there may be more, left for when this much is answered.
bool readTls(Connection &c)
{
    char buf[65536];
    c.wantWrite = false;
    while (!c.closing && !c.draining) {
        if (c.input.size() > (c.rpc ? kMaxLine : kMaxGreeting))
            return true;
        const int n = SSL_read(c.ssl, buf, sizeof buf);
        if (n <= 0) {
            afterTls(c, n);
            break;
        }
        c.input.append(buf, static_cast<std::size_t>(n));
    }
    return false;
}

void writeTls(Connection &c)
{
    while (!c.closing && !c.output.empty()) {
        const int n = SSL_write(c.ssl, c.output.data(),
                                static_cast<int>(c.output.size()));
        if (n <= 0)
            return afterTls(c, n);
        c.output.erase(0, static_cast<std::size_t>(n));
    }
}

void readPlain(Connection &c)
{
    char buf[65536];
    const ssize_t n = read(c.in, buf, sizeof buf);
    if (n > 0)
        c.input.append(buf, static_cast<std::size_t>(n));
    else if (n == 0 || (errno != EAGAIN && errno != EINTR))
        c.closing = true;
}

void writePlain(Connection &c)
{
    const ssize_t n = c.socket ? sendTo(c.out, c.output)
                               : write(c.out, c.output.data(),
                                       c.output.size());
    if (n > 0) {
        c.output.erase(0, static_cast<std::size_t>(n));
    } else if (n < 0 && errno != EAGAIN && errno != EINTR) {
        c.output.clear();
        c.closing = true;
    }
}

} // namespace

void LocalServer::Impl::acceptTcp(int listening)
{
    const int fd = accept(listening, nullptr, nullptr);
    if (fd < 0)
        return;
    nonBlocking(fd);
    noSignal(fd);
    int one = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
    Connection c;
    c.in = c.out = fd;
    c.socket = true;
    c.since = std::chrono::steady_clock::now();
    c.ssl = SSL_new(tls);
    if (!c.ssl) {
        close(fd);
        return;
    }
    SSL_set_fd(c.ssl, fd);
    SSL_set_accept_state(c.ssl);
    connections.push_back(std::move(c));
}

// @impl 0f87-6b38-eb2e-84d6
void LocalServer::Impl::dropStrangers()
{
    const auto now = std::chrono::steady_clock::now();
    int room = kMaxStrangers;
    for (auto c = connections.rbegin(); c != connections.rend(); ++c)
        if (c->isStranger() &&
            (--room < 0 || now - c->since > kGreetingTime))
            c->closing = true;
}

void LocalServer::Impl::acceptLocal(int listening, Session &session)
{
    const int fd = accept(listening, nullptr, nullptr);
    if (fd < 0)
        return;
    if (!sameUser(fd)) { // only the user's own processes
        close(fd);
        return;
    }
    nonBlocking(fd);
    noSignal(fd);
    Connection c;
    c.in = c.out = fd;
    c.socket = true;
    c.rpc = std::make_unique<RpcServer>(session);
    connections.push_back(std::move(c));
}

void LocalServer::Impl::answer(Connection &c, Session &session)
{
    for (std::size_t nl; !c.draining && (nl = c.input.find('\n')) !=
                                            std::string::npos;) {
        const std::string line = c.input.substr(0, nl);
        c.input.erase(0, nl + 1);
        if (line.find_first_not_of(" \t\r") == std::string::npos)
            continue;
        const std::string reply =
            c.rpc ? c.rpc->handle(line)
                  : authenticate(c, line, token, session);
        if (!reply.empty())
            c.output += reply + '\n';
    }
    if (c.input.size() > (c.isStranger() ? kMaxGreeting : kMaxLine))
        c.closing = true;
}

void LocalServer::Impl::serve(const pollfd &ready, Connection &c,
                              Session &session)
{
    if (c.ssl) {
        bool more = true;
        while (more) {
            more = readTls(c);
            answer(c, session);
        }
        writeTls(c);
        if (c.draining && c.output.empty())
            c.closing = true;
    } else if (ready.events & POLLIN) {
        readPlain(c);
        if (!c.closing)
            answer(c, session);
    } else if (ready.revents) {
        writePlain(c);
    }
}

void LocalServer::Impl::end(Connection &c)
{
    if (c.ssl) {
        SSL_shutdown(c.ssl);
        SSL_free(c.ssl);
        ERR_clear_error();
    }
    if (c.socket)
        close(c.in);
    else
        stdioOpen = false;
}

// @impl 0f87-6b19-975f-282f
void LocalServer::Impl::finish()
{
    // What the requests caused, every client hears of; not a network
    // client yet to authenticate.
    for (Connection &c : connections)
        if (c.rpc)
            for (const std::string &n : c.rpc->notifications())
                c.output += n + '\n';
    // A closed connection goes once its answers are out, and with it its
    // client: its lease, its place in line, its branch.
    for (auto it = connections.begin(); it != connections.end();) {
        if (it->closing && (it->output.empty() || it->ssl)) {
            end(*it);
            it = connections.erase(it);
        } else {
            ++it;
        }
    }
}

/// What to wait for from a connection: TLS reads and writes as it needs,
/// on one descriptor.
std::vector<pollfd> LocalServer::Impl::waitsOf(const Connection &c)
{
    if (c.ssl) {
        if (c.closing)
            return {};
        const bool writing = !c.output.empty() || c.wantWrite;
        return {{c.in, short(writing ? POLLIN | POLLOUT : POLLIN), 0}};
    }
    std::vector<pollfd> fds;
    if (!c.closing && !c.draining)
        fds.push_back({c.in, POLLIN, 0});
    if (!c.output.empty())
        fds.push_back({c.out, POLLOUT, 0});
    return fds;
}

// @impl 0f87-6b1a-4b77-4b19
bool LocalServer::step(int timeoutMs)
{
    if (stopping_)
        return false;
    // The pipe that wakes it, what it listens on, then the connections.
    std::vector<pollfd> fds = {{wake_[0], POLLIN, 0},
                               {listen_, POLLIN, 0},
                               {tcp_, POLLIN, 0}};
    const std::size_t first = fds.size();
    std::vector<Connection *> owner(first, nullptr);
    for (Connection &c : impl_->connections)
        for (const pollfd &fd : Impl::waitsOf(c)) {
            fds.push_back(fd);
            owner.push_back(&c);
        }
    if (poll(fds.data(), nfds_t(fds.size()), timeoutMs) < 0 &&
        errno != EINTR)
        throw Error("socket-failed", std::strerror(errno));
    session_.tick(); // a lease may have run out
    char drain[64];
    while (read(wake_[0], drain, sizeof drain) > 0) {
    }
    if (fds[1].revents)
        impl_->acceptLocal(listen_, session_);
    if (fds[2].revents)
        impl_->acceptTcp(tcp_);
    for (std::size_t i = first; i < fds.size(); ++i)
        if (fds[i].revents)
            impl_->serve(fds[i], *owner[i], session_);
    impl_->dropStrangers();
    impl_->finish();
    if (stdio_ && !impl_->stdioOpen)
        return false;
    return !stopping_;
}

} // namespace dp

#endif // _WIN32
