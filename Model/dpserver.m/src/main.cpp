// dpserver: the headless draftpad server. It speaks JSON-RPC 2.0, and
// MCP, on stdin and stdout, one message per line; diagnostics go to
// stderr. An MCP client starts it as a subprocess. With --listen or
// --socket it also serves other local clients of the same user on a
// Unix domain socket, each with its own lease and branch. With --tcp it
// serves clients over the network too, on the address given, with TLS;
// each must first give the token of --token-file. With --run it runs a
// Lua script on the drawing instead, headless, and exits.
//
// Usage: dpserver [--plugins DIR]... [--no-default-plugins]
//                 [--listen | --socket PATH] [--no-stdio]
//                 [--tcp HOST:PORT --tls-cert PEM --tls-key PEM
//                  --token-file FILE]
//                 [--lease-seconds S] [--lease-extensions N]
//                 [--run SCRIPT.lua] [FILE]
#include <dp/Error.h>
#include <dp/LocalServer.h>
#include <dp/Plugin.h>
#include <dp/Registry.h>
#include <dp/RpcServer.h>
#include <dp/Session.h>

#include <csignal>
#include <cstdlib>
#include <fstream>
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
                 "                [--run SCRIPT.lua] [FILE]\n";
}

dp::LocalServer *running = nullptr;

extern "C" void onSignal(int)
{
    if (running)
        running->stop();
}

} // namespace

// @impl 0f87-6b19-659b-9c7b
int main(int argc, char **argv)
{
    std::vector<std::string> dirs;
    bool defaults = true;
    std::string file;
    std::optional<std::string> socketPath;
    bool listen = false, stdio = true;
    std::optional<double> leaseSeconds;
    std::optional<int> leaseExtensions;
    std::string script;
    std::string tcp, cert, key, tokenFile;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--plugins" && i + 1 < argc)
            dirs.push_back(argv[++i]);
        else if (a == "--socket" && i + 1 < argc)
            socketPath = argv[++i];
        else if (a == "--listen")
            listen = true;
        else if (a == "--tcp" && i + 1 < argc)
            tcp = argv[++i];
        else if (a == "--tls-cert" && i + 1 < argc)
            cert = argv[++i];
        else if (a == "--tls-key" && i + 1 < argc)
            key = argv[++i];
        else if (a == "--token-file" && i + 1 < argc)
            tokenFile = argv[++i];
        else if (a == "--run" && i + 1 < argc)
            script = argv[++i];
        else if (a == "--no-stdio")
            stdio = false;
        else if (a == "--lease-seconds" && i + 1 < argc)
            leaseSeconds = std::atof(argv[++i]);
        else if (a == "--lease-extensions" && i + 1 < argc)
            leaseExtensions = std::atoi(argv[++i]);
        else if (a == "--no-default-plugins")
            defaults = false;
        else if (a == "-h" || a == "--help") {
            usage();
            return 0;
        } else if (!a.empty() && a[0] != '-' && file.empty())
            file = a;
        else {
            usage();
            return 2;
        }
    }
    if (const char *env = std::getenv("DRAFTPAD_PLUGIN_PATH")) {
        std::string s = env;
        for (std::size_t at = 0; at <= s.size();) {
            std::size_t end = s.find(':', at);
            if (end == std::string::npos)
                end = s.size();
            if (end > at)
                dirs.push_back(s.substr(at, end - at));
            at = end + 1;
        }
    }
    if (defaults)
        dirs.push_back((executableDir(argv[0]) / ".." / "lib").string());

    dp::Registry registry;
    dp::registerCoreCommands(registry);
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

    dp::Session session(registry);
    if (leaseSeconds && *leaseSeconds > 0)
        session.leaseConfig().seconds = *leaseSeconds;
    if (leaseExtensions && *leaseExtensions >= 0)
        session.leaseConfig().maxExtensions = *leaseExtensions;
    if (!file.empty()) {
        try {
            session.execute("document.open", {{"path", file}});
            session.execute("lease.release", nullptr);
        } catch (const dp::Error &e) {
            std::cerr << "dpserver: " << e.what() << "\n";
            return 1;
        }
    }
    // @impl 0f87-6b19-993d-5d2a
    if (!script.empty()) {
        // A headless script holds the first-class lease: it works on
        // the main branch, and saves through dp.document.save.
        std::ifstream in(script);
        if (!in) {
            std::cerr << "dpserver: cannot read " << script << "\n";
            return 1;
        }
        std::stringstream code;
        code << in.rdbuf();
        try {
            nlohmann::json r = session.execute(
                "script.run", {{"code", code.str()},
                               {"name", fs::path(script).filename()}});
            std::cout << r["output"].get<std::string>();
            if (!r["result"].is_null())
                std::cout << r["result"].dump() << "\n";
        } catch (const dp::Error &e) {
            std::cerr << "dpserver: " << script << ": " << e.code()
                      << ": " << e.what() << "\n";
            return 1;
        }
        return 0;
    }
    // @impl 0f87-6b19-a4b8-4fd2
    // Network access is opt-in, and complete or refused: an address
    // chosen explicitly, a certificate and a token.
    std::optional<dp::NetworkConfig> network;
    if (!tcp.empty() || !cert.empty() || !key.empty() ||
        !tokenFile.empty()) {
        auto colon = tcp.rfind(':');
        if (colon == std::string::npos || colon == 0 || cert.empty() ||
            key.empty() || tokenFile.empty()) {
            std::cerr << "dpserver: network access needs --tcp HOST:PORT, "
                         "--tls-cert, --tls-key and --token-file\n";
            return 2;
        }
        network = dp::NetworkConfig{};
        network->host = tcp.substr(0, colon);
        if (network->host.size() > 2 && network->host.front() == '[')
            network->host = network->host.substr(1, network->host.size() - 2);
        network->port = tcp.substr(colon + 1);
        network->certFile = cert;
        network->keyFile = key;
        try {
            network->token = dp::LocalServer::readToken(tokenFile);
        } catch (const dp::Error &e) {
            std::cerr << "dpserver: " << e.what() << "\n";
            return 1;
        }
    }
    if (!listen && !socketPath && !network) {
        if (!stdio) {
            usage();
            return 2;
        }
        dp::RpcServer(session).serve(std::cin, std::cout);
        return 0;
    }
    // @impl 0f87-6b19-975f-282f
    try {
        if (!socketPath && listen)
            socketPath = dp::LocalServer::defaultSocketPath();
        dp::LocalServer server(session, socketPath, stdio, network);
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
    } catch (const dp::Error &e) {
        std::cerr << "dpserver: " << e.what() << "\n";
        return 1;
    }
    return 0;
}
