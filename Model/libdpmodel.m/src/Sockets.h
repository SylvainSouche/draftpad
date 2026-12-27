/// @file Sockets.h
/// The sockets the server listens on, and those of its clients (POSIX).
#pragma once

#include <string>
#include <vector>

namespace dp::sockets {

/// Makes a descriptor neither block nor pass to child processes.
void nonBlocking(int fd);

/// A write to a socket whose other end is gone fails instead of killing
/// the process.
void noSignal(int fd);
/// Writes to a socket, likewise.
long sendTo(int fd, const std::string &data);

/// Whether a socket's peer runs as this user.
bool sameUser(int fd);

/// The directory the default sockets are in, draftpad-<uid> under
/// $TMPDIR (or /tmp), without making it.
std::string defaultDirectory();

/// Checks that a directory is the user's and closed to others.
/// @throws dp::Error "bad-socket-dir"
void checkDirectory(const std::string &dir);

/// A connection to a local socket, or -1 when nobody answers.
int connectLocal(const std::string &path);

/// Listens on a local socket that only this user can open, taking the
/// place of one a dead server left behind.
/// @throws dp::Error "socket-in-use", "bad-socket-dir", "socket-failed"
int listenLocal(const std::string &path);

/// Listens on host:port, explicitly given.
/// @throws dp::Error "network-failed"
int listenTcp(const std::string &host, const std::string &port);

/// The port a socket is bound to.
std::string boundPort(int fd);

} // namespace dp::sockets
