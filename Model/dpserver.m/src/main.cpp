// dpserver: the headless draftpad server. It speaks JSON-RPC 2.0, and
// MCP, on stdin and stdout, one message per line; diagnostics go to
// stderr. An MCP client starts it as a subprocess. With --listen or
// --socket it also serves other local clients of the same user on a
// Unix domain socket, each with its own lease and branch. With --tcp it
// serves clients over the network too, on the address given, with TLS;
// each must first give the token of --token-file. With --run it runs a
// Lua script on the drawing instead, headless, and exits. With --connect
// it has no drawing of its own: an MCP client that starts it so drives
// the one open in a running draftpad.
//
// Usage: dpserver [--plugins DIR]... [--no-default-plugins]
//                 [--listen | --socket PATH] [--no-stdio]
//                 [--tcp HOST:PORT --tls-cert PEM --tls-key PEM
//                  --token-file FILE]
//                 [--lease-seconds S] [--lease-extensions N]
//                 [--run SCRIPT.lua] [FILE]
//        dpserver --connect [PATH]
#include <dp/Error.h>
#include <dp/JsonText.h>
#include <dp/LocalServer.h>
#include <dp/Plugin.h>
#include <dp/Registry.h>
#include <dp/Relay.h>
#include <dp/RpcServer.h>
#include <dp/Session.h>

#include <cmath>
#include <csignal>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <map>
#include <optional>
#include <sstream>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

#if defined(__APPLE__)
#include <mach-o/dyld.h>
#elif defined(__FreeBSD__)
#include <sys/types.h>
#include <sys/sysctl.h>
#elif defined(_WIN32)
#include <windows.h>
#endif

namespace {

namespace fs = std::filesystem;

/// The directory of the running executable.
fs::path executableDir(const char *argv0)
{
#if defined(__APPLE__)
    char buf[4096];
    uint32_t size = sizeof buf;
    if (_NSGetExecutablePath(buf, &size) == 0)
        return fs::weakly_canonical(buf).parent_path();
#elif defined(__FreeBSD__)
    int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PATHNAME, -1};
    char buf[4096];
    size_t size = sizeof buf;
    if (sysctl(mib, 4, buf, &size, nullptr, 0) == 0)
        return fs::path(buf).parent_path();
#elif defined(_WIN32)
    wchar_t buf[4096];
    DWORD n = ::GetModuleFileNameW(nullptr, buf, 4096);
    if (n > 0 && n < 4096)
        return fs::path(std::wstring(buf, n)).parent_path();
#elif defined(__linux__)
    std::error_code ec;
    fs::path p = fs::read_symlink("/proc/self/exe", ec);
    if (!ec)
        return p.parent_path();
#endif
    return fs::weakly_canonical(argv0).parent_path();
}

void usage()
{
    std::cerr << "usage: dpserver [--plugins DIR]... "
                 "[--no-default-plugins]\n"
                 "                [--listen | --socket PATH] [--no-stdio]\n"
                 "                [--tcp HOST:PORT --tls-cert PEM "
                 "--tls-key PEM\n"
                 "                 --token-file FILE]\n"
                 "                [--lease-seconds S] "
                 "[--lease-extensions N]\n"
                 "                [--run SCRIPT.lua] [FILE]\n"
                 "       dpserver --connect [PATH]\n";
}

/// What the command line asks.
struct Options {
    std::vector<std::string> pluginDirs;
    bool defaultPlugins = true;
    std::string file, script;
    std::optional<std::string> socketPath;
    bool listen = false, stdio = true, help = false;
    bool connect = false; ///< Join a running one, at file if given.
    double leaseSeconds = 0;
    int leaseExtensions = -1;
    std::string tcp, cert, key, tokenFile;
};

// @impl 0f87-6b38-eb31-7687
/// A number given to an option, whole, and not below the least it can be.
/// @throws dp::Error "usage"
double numberOf(const std::string &option, const char *given, double least)
{
    char *end = nullptr;
    const double v = std::strtod(given, &end);
    if (end == given || *end || !std::isfinite(v) || v < least || v > 1e9)
        throw dp::Error("usage", option + " takes a number, not below " +
                                     (least > 0 ? "0.1" : "0") + ": " +
                                     given);
    return v;
}

/// Reads the command line; none when it is wrong.
/// @throws dp::Error "usage", when it can say why
std::optional<Options> optionsOf(int argc, char **argv)
{
    Options o;
    const std::map<std::string, std::function<void(const char *)>> valued = {
        {"--plugins", [&](const char *v) { o.pluginDirs.push_back(v); }},
        {"--socket", [&](const char *v) { o.socketPath = v; }},
        {"--tcp", [&](const char *v) { o.tcp = v; }},
        {"--tls-cert", [&](const char *v) { o.cert = v; }},
        {"--tls-key", [&](const char *v) { o.key = v; }},
        {"--token-file", [&](const char *v) { o.tokenFile = v; }},
        {"--run", [&](const char *v) { o.script = v; }},
        {"--lease-seconds",
         [&](const char *v) {
             o.leaseSeconds = numberOf("--lease-seconds", v, 0.1);
         }},
        {"--lease-extensions",
         [&](const char *v) {
             const double n = numberOf("--lease-extensions", v, 0);
             if (n != std::floor(n))
                 throw dp::Error("usage", "--lease-extensions takes a "
                                          "whole number");
             o.leaseExtensions = static_cast<int>(n);
         }}};
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (auto it = valued.find(a); it != valued.end()) {
            if (++i == argc)
                return std::nullopt;
            it->second(argv[i]);
        } else if (a == "--listen") {
            o.listen = true;
        } else if (a == "--no-stdio") {
            o.stdio = false;
        } else if (a == "--no-default-plugins") {
            o.defaultPlugins = false;
        } else if (a == "--connect") {
            o.connect = true;
        } else if (a == "-h" || a == "--help") {
            o.help = true;
        } else if (!a.empty() && a[0] != '-' && o.file.empty()) {
            o.file = a;
        } else {
            return std::nullopt;
        }
    }
    return o;
}

/// The directories of $DRAFTPAD_PLUGIN_PATH.
std::vector<std::string> pluginPath()
{
    std::vector<std::string> dirs;
    const char *env = std::getenv("DRAFTPAD_PLUGIN_PATH");
    std::stringstream path(env ? env : "");
    for (std::string dir; std::getline(path, dir, ':');)
        if (!dir.empty())
            dirs.push_back(dir);
    return dirs;
}

void loadPlugins(dp::Registry &registry, const Options &o,
                 const char *argv0)
{
    std::vector<std::string> dirs = o.pluginDirs;
    for (const std::string &dir : pluginPath())
        dirs.push_back(dir);
    if (o.defaultPlugins)
        dirs.push_back((executableDir(argv0) / ".." / "lib").string());
    for (const std::string &dir : dirs)
        for (const dp::PluginLoadResult &r :
             dp::PluginLoader::loadDirectory(dir, registry)) {
            if (r.loaded)
                std::cerr << "dpserver: loaded plugin " << r.name << " "
                          << r.version << " from " << r.path << "\n";
            else
                std::cerr << "dpserver: plugin " << r.path
                          << " not loaded: " << r.error << "\n";
        }
}

// @impl 0f87-6b19-993d-5d2a
/// Runs a script headless. It holds the first-class lease: it works on
/// the main branch, and saves through dp.document.save.
void runScript(dp::Session &session, const std::string &script)
{
    std::ifstream in(script);
    if (!in)
        throw dp::Error("no-file", "cannot read " + script);
    std::stringstream code;
    code << in.rdbuf();
    nlohmann::json r;
    try {
        r = session.execute("script.run",
                            {{"code", code.str()},
                             {"name", fs::path(script).filename()}});
    } catch (const dp::Error &e) {
        throw dp::Error(e.code(), script + ": " + e.code() + ": " +
                                      e.what());
    }
    std::cout << r["output"].get<std::string>();
    if (!r["result"].is_null())
        std::cout << dp::textOf(r["result"]) << "\n";
}

// @impl 0f87-6b19-a4b8-4fd2
/// Network access is opt-in, and complete or refused: an address chosen
/// explicitly, a certificate and a token. None when it is not asked.
std::optional<dp::NetworkConfig> networkOf(const Options &o)
{
    if (o.tcp.empty() && o.cert.empty() && o.key.empty() &&
        o.tokenFile.empty())
        return std::nullopt;
    const auto colon = o.tcp.rfind(':');
    if (colon == std::string::npos || colon == 0 || o.cert.empty() ||
        o.key.empty() || o.tokenFile.empty())
        throw dp::Error("usage", "network access needs --tcp HOST:PORT, "
                                 "--tls-cert, --tls-key and --token-file");
    dp::NetworkConfig n;
    n.host = o.tcp.substr(0, colon);
    if (n.host.size() > 2 && n.host.front() == '[')
        n.host = n.host.substr(1, n.host.size() - 2);
    n.port = o.tcp.substr(colon + 1);
    n.certFile = o.cert;
    n.keyFile = o.key;
    n.token = dp::LocalServer::readToken(o.tokenFile);
    return n;
}

dp::LocalServer *running = nullptr;

extern "C" void onSignal(int)
{
    if (running)
        running->stop();
}

// @impl 0f87-6b19-975f-282f
void serve(dp::Session &session, const Options &o,
           std::optional<dp::NetworkConfig> network)
{
    std::optional<std::string> path = o.socketPath;
    if (!path && o.listen)
        path = dp::LocalServer::defaultSocketPath();
    if (!path && !network) {
        dp::RpcServer(session).serve(std::cin, std::cout);
        return;
    }
    dp::LocalServer server(session, path, o.stdio, std::move(network));
    if (!server.socketPath().empty())
        std::cerr << "dpserver: listening on " << server.socketPath()
                  << "\n";
    if (!server.networkAddress().empty())
        std::cerr << "dpserver: listening on " << server.networkAddress()
                  << " (TLS)\n";
    running = &server;
    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);
#ifdef SIGPIPE
    std::signal(SIGPIPE, SIG_IGN);
#endif
    server.run();
    running = nullptr;
}

/// Joins stdin and stdout to a running draftpad: the socket given, or
/// the only one of this user's that answers.
void connect(std::string path)
{
    if (path.empty()) {
        const std::vector<std::string> live = dp::liveSockets();
        if (live.empty())
            throw dp::Error("socket-failed", "no draftpad is running");
        if (live.size() > 1) {
            std::string all;
            for (const std::string &p : live)
                all += "\n  " + p;
            throw dp::Error("usage", "several are running; give one:" + all);
        }
        path = live.front();
    }
#ifdef SIGPIPE
    std::signal(SIGPIPE, SIG_IGN);
#endif
    dp::relay(path, 0, 1);
}

void run(const Options &o, const char *argv0)
{
    if (o.connect)
        return connect(o.file);
    dp::Registry registry;
    dp::registerCoreCommands(registry);
    loadPlugins(registry, o, argv0);
    dp::Session session(registry);
    if (o.leaseSeconds > 0)
        session.leaseConfig().seconds = o.leaseSeconds;
    if (o.leaseExtensions >= 0)
        session.leaseConfig().maxExtensions = o.leaseExtensions;
    if (!o.file.empty()) {
        session.execute("document.open", {{"path", o.file}});
        session.execute("lease.release", nullptr);
    }
    if (!o.script.empty())
        return runScript(session, o.script);
    serve(session, o, networkOf(o));
}

} // namespace

// @impl 0f87-6b19-659b-9c7b
int main(int argc, char **argv)
{
    try {
        const std::optional<Options> o = optionsOf(argc, argv);
        const bool served =
            o && (o->stdio || o->listen || o->socketPath ||
                  !o->tcp.empty() || !o->script.empty());
        if (!served || o->help) {
            usage();
            return o && o->help ? 0 : 2;
        }
        run(*o, argv[0]);
    } catch (const dp::Error &e) {
        std::cerr << "dpserver: " << e.what() << "\n";
        return e.code() == "usage" ? 2 : 1;
    } catch (const std::exception &e) {
        std::cerr << "dpserver: " << e.what() << "\n";
        return 1;
    }
    return 0;
}
