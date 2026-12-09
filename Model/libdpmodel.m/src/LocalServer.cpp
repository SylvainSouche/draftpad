#include <dp/Error.h>
#include <dp/LocalServer.h>
#include <dp/RpcServer.h>
#include <dp/Session.h>

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <list>
#include <vector>

#include <fcntl.h>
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
struct Connection {
    int in = -1, out = -1;
    bool socket = false;
    bool closing = false;
    std::string input, output;
    std::unique_ptr<RpcServer> rpc;
};

struct LocalServer::Impl {
    std::list<Connection> connections;
    bool stdioOpen = false;
};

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
                         std::optional<std::string> socketPath, bool stdio)
    : session_(session), stdio_(stdio), impl_(std::make_unique<Impl>())
{
    if (pipe(wake_) != 0)
        throw Error("socket-failed", "cannot create a pipe");
    nonBlocking(wake_[0]);
    nonBlocking(wake_[1]);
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
    for (Connection &c : impl_->connections)
        if (c.socket)
            close(c.in);
    impl_->connections.clear();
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
    auto &conns = impl_->connections;
    while (!stopping_) {
        std::vector<pollfd> fds;
        fds.push_back({wake_[0], POLLIN, 0});
        if (listen_ >= 0)
            fds.push_back({listen_, POLLIN, 0});
        std::vector<Connection *> owner(fds.size(), nullptr);
        for (Connection &c : conns) {
            if (!c.closing) {
                fds.push_back({c.in, POLLIN, 0});
                owner.push_back(&c);
            }
            if (!c.output.empty()) {
                fds.push_back({c.out, POLLOUT, 0});
                owner.push_back(&c);
            }
        }
        if (poll(fds.data(), fds.size(), 250) < 0 && errno != EINTR)
            throw Error("socket-failed", std::strerror(errno));
        session_.tick(); // a lease may have run out
        char drain[64];
        while (read(wake_[0], drain, sizeof drain) > 0) {
        }
        for (std::size_t i = 1; i < fds.size(); ++i) {
            if (!fds[i].revents)
                continue;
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
                for (std::size_t nl; (nl = c.input.find('\n')) !=
                                     std::string::npos;) {
                    std::string line = c.input.substr(0, nl);
                    c.input.erase(0, nl + 1);
                    if (line.find_first_not_of(" \t\r") ==
                        std::string::npos)
                        continue;
                    std::string reply = c.rpc->handle(line);
                    if (!reply.empty())
                        c.output += reply + '\n';
                }
                if (c.input.size() > kMaxLine)
                    c.closing = true;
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
            for (const std::string &n : c.rpc->notifications())
                c.output += n + '\n';
        // A closed connection goes once its answers are out, and with it
        // its client: its lease, its place in line, its branch.
        for (auto it = conns.begin(); it != conns.end();) {
            if (it->closing && (it->output.empty() || it->socket)) {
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
            return;
    }
}

} // namespace dp
