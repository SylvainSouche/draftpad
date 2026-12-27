// The sockets the server listens on, and those of its clients.
#ifndef _WIN32

#include "Sockets.h"

#include <dp/Error.h>

#include <cerrno>
#include <cstdlib>
#include <cstring>

#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

namespace dp::sockets {

namespace {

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

void nonBlocking(int fd)
{
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
    fcntl(fd, F_SETFD, FD_CLOEXEC);
}

void noSignal([[maybe_unused]] int fd)
{
#ifdef SO_NOSIGPIPE
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
}

long sendTo(int fd, const std::string &data)
{
#ifdef MSG_NOSIGNAL
    return send(fd, data.data(), data.size(), MSG_NOSIGNAL);
#else
    return write(fd, data.data(), data.size());
#endif
}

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

std::string defaultDirectory()
{
    const char *tmp = std::getenv("TMPDIR");
    std::string base = tmp && *tmp ? tmp : "/tmp";
    if (base.back() != '/')
        base += '/';
    return base + "draftpad-" + std::to_string(geteuid());
}

void checkDirectory(const std::string &dir)
{
    struct stat st;
    if (lstat(dir.c_str(), &st) != 0 || !S_ISDIR(st.st_mode) ||
        st.st_uid != geteuid() || (st.st_mode & 077) != 0)
        throw Error("bad-socket-dir",
                    "the socket's directory must belong to the user and "
                    "be closed to others: " + dir);
}

int connectLocal(const std::string &path)
{
    const sockaddr_un a = address(path);
    const int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0)
        return -1;
    if (connect(fd, reinterpret_cast<const sockaddr *>(&a), sizeof a) != 0) {
        close(fd);
        return -1;
    }
    noSignal(fd);
    return fd;
}

int listenLocal(const std::string &path)
{
    const auto slash = path.rfind('/');
    checkDirectory(slash == std::string::npos ? "."
                   : slash == 0               ? "/"
                                              : path.substr(0, slash));
    sockaddr_un a = address(path);
    struct stat st;
    if (lstat(path.c_str(), &st) == 0) {
        // A live server answers; a dead one left its socket behind.
        const int probe = connectLocal(path);
        const bool live = probe >= 0;
        if (live)
            close(probe);
        if (live || !S_ISSOCK(st.st_mode))
            throw Error("socket-in-use", path + " is in use");
        unlink(path.c_str());
    }
    const int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0)
        throw Error("socket-failed", std::strerror(errno));
    mode_t mask = umask(077);
    int bound = bind(fd, reinterpret_cast<sockaddr *>(&a), sizeof a);
    umask(mask);
    if (bound != 0 || chmod(path.c_str(), 0600) != 0 ||
        listen(fd, 16) != 0) {
        int err = errno;
        close(fd);
                throw Error("socket-failed", std::strerror(err));
    }
    return fd;
}

int listenTcp(const std::string &host, const std::string &port)
{
    addrinfo hints{}, *found = nullptr;
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE | AI_NUMERICSERV;
    if (host.empty())
        throw Error("network-failed", "the listening address is required");
    int rc = getaddrinfo(host.c_str(), port.c_str(), &hints, &found);
    if (rc != 0)
        throw Error("network-failed",
                    host + ":" + port + ": " + gai_strerror(rc));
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
        throw Error("network-failed", host + ":" + port + ": " + why);
    return fd;
}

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

} // namespace dp::sockets

#endif // _WIN32
