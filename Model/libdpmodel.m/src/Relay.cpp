// Joining stdin and stdout to the socket of a running draftpad.
#ifndef _WIN32

#include "Sockets.h"

#include <dp/Error.h>
#include <dp/Relay.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <filesystem>

#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace dp {

namespace {

namespace fs = std::filesystem;

/// Passes on what is ready, all of it; false at the end.
bool pass(int from, int to)
{
    char buf[65536];
    const ssize_t n = read(from, buf, sizeof buf);
    if (n < 0 && errno == EINTR)
        return true;
    if (n <= 0)
        return false;
    for (ssize_t at = 0; at < n;) {
        const ssize_t w = write(to, buf + at, std::size_t(n - at));
        if (w > 0)
            at += w;
        else if (errno != EINTR)
            return false;
    }
    return true;
}

} // namespace

std::vector<std::string> liveSockets()
{
    std::vector<std::pair<fs::file_time_type, std::string>> found;
    std::error_code ec;
    for (const fs::directory_entry &e :
         fs::directory_iterator(sockets::defaultDirectory(), ec)) {
        if (e.path().extension() != ".sock")
            continue;
        const int fd = sockets::connectLocal(e.path());
        if (fd < 0)
            continue; // left by a dead one
        close(fd);
        found.emplace_back(e.last_write_time(ec), e.path());
    }
    std::sort(found.rbegin(), found.rend());
    std::vector<std::string> paths;
    for (auto &[time, path] : found)
        paths.push_back(std::move(path));
    return paths;
}

void relay(const std::string &path, int in, int out)
{
    const int fd = sockets::connectLocal(path);
    if (fd < 0)
        throw Error("socket-failed", "nobody answers at " + path);
    bool asking = true;
    for (;;) {
        pollfd fds[2] = {{fd, POLLIN, 0}, {asking ? in : -1, POLLIN, 0}};
        if (poll(fds, 2, -1) < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        if (fds[0].revents && !pass(fd, out))
            break;
        if (fds[1].revents && !pass(in, fd)) {
            asking = false; // the answers may still come
            shutdown(fd, SHUT_WR);
        }
    }
    close(fd);
}

} // namespace dp

#endif // _WIN32
