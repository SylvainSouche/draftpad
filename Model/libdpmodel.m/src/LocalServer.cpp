#include <dp/Error.h>
#include <dp/LocalServer.h>
#include <dp/RpcServer.h>
#include <dp/Session.h>

#ifdef _WIN32
// On Windows, for now, stdio only: an agent starts dpserver and talks
// to it on its standard input and output. The local socket and the
// network listener are POSIX code (poll, Unix sockets, permissions)
// not yet ported: asked for, they say so.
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

} // namespace dp

#else

#include <nlohmann/json.hpp>

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <list>
#include <regex>
#include <sstream>
#include <vector>

#include <openssl/crypto.h>
#include <openssl/err.h>
#include <openssl/ssl.h>

#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

namespace dp {

namespace {

constexpr std::size_t kMaxLine = 16u << 20; // a message, at most

void nonBlocking(int fd)
{
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
    fcntl(fd, F_SETFD, FD_CLOEXEC);
}

/// Whether a socket's peer runs as this user.
bool sameUser(int fd)
{
#if defined(__linux__)
    struct ucred cr;
    socklen_t len = sizeof cr;
    if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cr, &len) != 0)
        return false;
    return cr.uid == geteuid();
#else
    uid_t uid;
    gid_t gid;
    return getpeereid(fd, &uid, &gid) == 0 && uid == geteuid();
#endif
}

/// Checks that a directory is the user's and closed to others.
void checkDirectory(const std::string &dir)
{
    struct stat st;
    if (lstat(dir.c_str(), &st) != 0 || !S_ISDIR(st.st_mode) ||
        st.st_uid != geteuid() || (st.st_mode & 077) != 0)
        throw Error("bad-socket-dir",
                    "the socket's directory must belong to the user and "
                    "be closed to others: " + dir);
}

sockaddr_un address(const std::string &path)
{
    sockaddr_un a{};
    a.sun_family = AF_UNIX;
    if (path.size() >= sizeof a.sun_path)
        throw Error("socket-failed", "socket path too long: " + path);
    std::memcpy(a.sun_path, path.c_str(), path.size() + 1);
    return a;
}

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

/// A socket listening on host:port, explicitly given.
int listenTcp(const NetworkConfig &n)
{
    addrinfo hints{}, *found = nullptr;
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE | AI_NUMERICSERV;
    if (n.host.empty())
        throw Error("network-failed", "the listening address is required");
    int rc = getaddrinfo(n.host.c_str(), n.port.c_str(), &hints, &found);
    if (rc != 0)
        throw Error("network-failed", n.host + ":" + n.port + ": " +
                                          gai_strerror(rc));
    int fd = -1;
    std::string why = "no address";
    for (addrinfo *a = found; a && fd < 0; a = a->ai_next) {
        fd = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
        if (fd < 0)
            continue;
        int one = 1;
        setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
        if (bind(fd, a->ai_addr, a->ai_addrlen) != 0 ||
            listen(fd, 16) != 0) {
            why = std::strerror(errno);
            close(fd);
            fd = -1;
        }
    }
    freeaddrinfo(found);
    if (fd < 0)
        throw Error("network-failed", n.host + ":" + n.port + ": " + why);
    return fd;
}

/// The port a socket is bound to.
std::string boundPort(int fd)
{
    sockaddr_storage a{};
    socklen_t len = sizeof a;
    getsockname(fd, reinterpret_cast<sockaddr *>(&a), &len);
    unsigned port = a.ss_family == AF_INET6
                        ? ntohs(reinterpret_cast<sockaddr_in6 &>(a).sin6_port)
                        : ntohs(reinterpret_cast<sockaddr_in &>(a).sin_port);
    return std::to_string(port);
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
        nlohmann::json m = nlohmann::json::parse(line);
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
    const char *tmp = std::getenv("TMPDIR");
    std::string base = tmp && *tmp ? tmp : "/tmp";
    if (base.back() != '/')
        base += '/';
    std::string dir = base + "draftpad-" + std::to_string(geteuid());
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
        tcp_ = listenTcp(*network);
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
    if (!socketPath)
        return;
    std::string path = *socketPath;
    auto slash = path.rfind('/');
    checkDirectory(slash == std::string::npos ? "."
                   : slash == 0               ? "/"
                                              : path.substr(0, slash));
    sockaddr_un a = address(path);
    struct stat st;
    if (lstat(path.c_str(), &st) == 0) {
        // A live server answers; a dead one left its socket behind.
        int probe = socket(AF_UNIX, SOCK_STREAM, 0);
        bool live = probe >= 0 &&
                    connect(probe, reinterpret_cast<sockaddr *>(&a),
                            sizeof a) == 0;
        if (probe >= 0)
            close(probe);
        if (live || !S_ISSOCK(st.st_mode))
            throw Error("socket-in-use", path + " is in use");
        unlink(path.c_str());
    }
    listen_ = socket(AF_UNIX, SOCK_STREAM, 0);
    if (listen_ < 0)
        throw Error("socket-failed", std::strerror(errno));
    mode_t mask = umask(077);
    int bound = bind(listen_, reinterpret_cast<sockaddr *>(&a), sizeof a);
    umask(mask);
    if (bound != 0 || chmod(path.c_str(), 0600) != 0 ||
        listen(listen_, 16) != 0) {
        int err = errno;
        close(listen_);
        listen_ = -1;
        throw Error("socket-failed", std::strerror(err));
    }
    nonBlocking(listen_);
    path_ = path;
}

LocalServer::~LocalServer()
{
    for (Connection &c : impl_->connections) {
        if (c.ssl)
            SSL_free(c.ssl);
        if (c.socket)
            close(c.in);
    }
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

// @impl 0f87-6b1a-4b77-4b19
bool LocalServer::step(int timeoutMs)
{
    auto &conns = impl_->connections;
    if (stopping_)
        return false;
    {
        std::vector<pollfd> fds;
        fds.push_back({wake_[0], POLLIN, 0});
        if (listen_ >= 0)
            fds.push_back({listen_, POLLIN, 0});
        if (tcp_ >= 0)
            fds.push_back({tcp_, POLLIN, 0});
        std::vector<Connection *> owner(fds.size(), nullptr);
        for (Connection &c : conns) {
            if (c.ssl) { // TLS reads and writes as it needs
                if (c.closing)
                    continue;
                short ev = POLLIN;
                if (!c.output.empty() || c.wantWrite)
                    ev |= POLLOUT;
                fds.push_back({c.in, ev, 0});
                owner.push_back(&c);
                continue;
            }
            if (!c.closing && !c.draining) {
                fds.push_back({c.in, POLLIN, 0});
                owner.push_back(&c);
            }
            if (!c.output.empty()) {
                fds.push_back({c.out, POLLOUT, 0});
                owner.push_back(&c);
            }
        }
        if (poll(fds.data(), fds.size(), timeoutMs) < 0 && errno != EINTR)
            throw Error("socket-failed", std::strerror(errno));
        session_.tick(); // a lease may have run out
        char drain[64];
        while (read(wake_[0], drain, sizeof drain) > 0) {
        }
        auto lines = [&](Connection &c) {
            for (std::size_t nl;
                 !c.draining && (nl = c.input.find('\n')) !=
                                    std::string::npos;) {
                std::string line = c.input.substr(0, nl);
                c.input.erase(0, nl + 1);
                if (line.find_first_not_of(" \t\r") == std::string::npos)
                    continue;
                std::string reply =
                    c.rpc ? c.rpc->handle(line)
                          : authenticate(c, line, impl_->token, session_);
                if (!reply.empty())
                    c.output += reply + '\n';
            }
            if (c.input.size() > kMaxLine)
                c.closing = true;
        };
        for (std::size_t i = 1; i < fds.size(); ++i) {
            if (!fds[i].revents)
                continue;
            if (fds[i].fd == tcp_ && !owner[i]) {
                int fd = accept(tcp_, nullptr, nullptr);
                if (fd < 0)
                    continue;
                nonBlocking(fd);
                int one = 1;
#ifdef SO_NOSIGPIPE
                setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
                setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
                Connection c;
                c.in = c.out = fd;
                c.socket = true;
                c.ssl = SSL_new(impl_->tls);
                if (!c.ssl) {
                    close(fd);
                    continue;
                }
                SSL_set_fd(c.ssl, fd);
                SSL_set_accept_state(c.ssl);
                conns.push_back(std::move(c));
                continue;
            }
            if (owner[i] && owner[i]->ssl) {
                Connection &c = *owner[i];
                c.wantWrite = false;
                // Reads first: they also run the handshake.
                char buf[65536];
                while (!c.closing && !c.draining) {
                    int n = SSL_read(c.ssl, buf, sizeof buf);
                    if (n > 0) {
                        c.input.append(buf, static_cast<std::size_t>(n));
                        continue;
                    }
                    int e = SSL_get_error(c.ssl, n);
                    if (e == SSL_ERROR_WANT_WRITE)
                        c.wantWrite = true;
                    else if (e != SSL_ERROR_WANT_READ)
                        c.closing = true;
                    ERR_clear_error();
                    break;
                }
                lines(c);
                while (!c.closing && !c.output.empty()) {
                    int n = SSL_write(c.ssl, c.output.data(),
                                      static_cast<int>(c.output.size()));
                    if (n > 0) {
                        c.output.erase(0, static_cast<std::size_t>(n));
                        continue;
                    }
                    int e = SSL_get_error(c.ssl, n);
                    if (e == SSL_ERROR_WANT_WRITE)
                        c.wantWrite = true;
                    else if (e != SSL_ERROR_WANT_READ)
                        c.closing = true;
                    ERR_clear_error();
                    break;
                }
                if (c.draining && c.output.empty())
                    c.closing = true;
                continue;
            }
            if (fds[i].fd == listen_ && !owner[i]) {
                int fd = accept(listen_, nullptr, nullptr);
                if (fd < 0)
                    continue;
                if (!sameUser(fd)) { // only the user's own processes
                    close(fd);
                    continue;
                }
                nonBlocking(fd);
#ifdef SO_NOSIGPIPE
                int one = 1;
                setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
                Connection c;
                c.in = c.out = fd;
                c.socket = true;
                c.rpc = std::make_unique<RpcServer>(session_);
                conns.push_back(std::move(c));
                continue;
            }
            Connection &c = *owner[i];
            if (fds[i].events & POLLIN) {
                char buf[65536];
                ssize_t n = read(c.in, buf, sizeof buf);
                if (n == 0 || (n < 0 && errno != EAGAIN && errno != EINTR)) {
                    c.closing = true;
                    continue;
                }
                if (n < 0)
                    continue;
                c.input.append(buf, static_cast<std::size_t>(n));
                lines(c);
            } else if (fds[i].events & POLLOUT) {
#ifdef MSG_NOSIGNAL
                ssize_t n = c.socket ? send(c.out, c.output.data(),
                                            c.output.size(), MSG_NOSIGNAL)
                                     : write(c.out, c.output.data(),
                                             c.output.size());
#else
                ssize_t n = write(c.out, c.output.data(), c.output.size());
#endif
                if (n > 0)
                    c.output.erase(0, static_cast<std::size_t>(n));
                else if (n < 0 && errno != EAGAIN && errno != EINTR)
                    c.output.clear(), c.closing = true;
            }
        }
        // @impl 0f87-6b19-975f-282f
        // What the requests caused, every client hears of.
        for (Connection &c : conns)
            if (c.rpc) // not to a network client yet to authenticate
                for (const std::string &n : c.rpc->notifications())
                    c.output += n + '\n';
        // A closed connection goes once its answers are out, and with it
        // its client: its lease, its place in line, its branch.
        for (auto it = conns.begin(); it != conns.end();) {
            if (it->closing && (it->output.empty() || it->socket)) {
                if (it->ssl) {
                    SSL_shutdown(it->ssl);
                    SSL_free(it->ssl);
                    ERR_clear_error();
                }
                if (!it->socket)
                    impl_->stdioOpen = false;
                else
                    close(it->in);
                it = conns.erase(it);
            } else {
                ++it;
            }
        }
        if (stdio_ && !impl_->stdioOpen)
            return false;
    }
    return !stopping_;
}

} // namespace dp

#endif // _WIN32
