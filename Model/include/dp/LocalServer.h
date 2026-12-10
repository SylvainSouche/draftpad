/// @file LocalServer.h
/// Serving a session to several local clients at once.
#pragma once

#include <dp/Export.h>

#include <atomic>
#include <memory>
#include <optional>
#include <string>

namespace dp {

class Session;

/// Network access, off unless given: TCP on an address chosen
/// explicitly, encrypted with TLS, each client authenticating with a
/// token before anything else.
struct NetworkConfig {
    std::string host;     ///< The address to listen on, e.g. 127.0.0.1.
    std::string port;     ///< The port, e.g. 7820.
    std::string certFile; ///< The server certificate (PEM).
    std::string keyFile;  ///< Its private key (PEM).
    std::string token;    ///< The shared secret clients present.
};

/// Serves a session over JSON-RPC to several clients at once: the
/// process's stdin and stdout, when asked, and a Unix domain socket that
/// only the user's account can open. Each connection is a client of its
/// own, with its own lease and branch; requests run one at a time on the
/// thread that calls run(), and notifications are sent as they arise.
class DP_API LocalServer {
public:
    /// A server, listening on socketPath if given. Its directory must
    /// belong to the user and be closed to others; the socket itself is
    /// made readable and writable by the user only.
    /// @throws dp::Error "socket-in-use", "bad-socket-dir" or
    ///         "socket-failed"
    /// With network, it also listens there.
    /// @throws dp::Error "network-failed" or "bad-tls" as well
    LocalServer(Session &session, std::optional<std::string> socketPath,
                bool stdio,
                std::optional<NetworkConfig> network = std::nullopt);
    /// Closes every connection and removes the socket.
    ~LocalServer();

    LocalServer(const LocalServer &) = delete;
    LocalServer &operator=(const LocalServer &) = delete;

    /// The socket's path, or empty when there is none.
    const std::string &socketPath() const { return path_; }
    /// The network address listened on, host:port, or empty.
    const std::string &networkAddress() const { return address_; }

    /// Reads a token file: it must be closed to other users and hold
    /// 16 characters at least.
    /// @throws dp::Error "bad-token"
    static std::string readToken(const std::string &path);

    /// Serves until stop() is called or, when stdio is served, until
    /// stdin ends.
    void run();
    /// Serves what is waiting, waiting up to timeoutMs for something
    /// (0: not at all): for a caller with its own event loop, such as
    /// the GUI, which runs the requests on its own thread. Returns
    /// false once serving is over (stop(), or the end of stdin).
    bool step(int timeoutMs);

    /// Makes run() return; callable from any thread or signal handler.
    void stop();

    /// The default socket path: draftpad-<uid>/<pid>.sock under
    /// $TMPDIR (or /tmp), the directory being created closed to others.
    static std::string defaultSocketPath();

private:
    struct Impl;
    Session &session_;
    std::string path_;
    bool stdio_;
    int listen_ = -1;
    int tcp_ = -1;
    std::string address_;
    int wake_[2] = {-1, -1};
    std::atomic<bool> stopping_{false};
    std::unique_ptr<Impl> impl_;
};

} // namespace dp
