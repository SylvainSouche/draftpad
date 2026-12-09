// dpserver: the headless draftpad server. It speaks JSON-RPC 2.0, and
// MCP, on stdin and stdout, one message per line; diagnostics go to
// stderr. An MCP client starts it as a subprocess.
//
// Usage: dpserver [--plugins DIR]... [--no-default-plugins] [FILE]
#include <dp/Error.h>
#include <dp/Plugin.h>
#include <dp/Registry.h>
#include <dp/RpcServer.h>
#include <dp/Session.h>

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

#if defined(__APPLE__)
#include <mach-o/dyld.h>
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
                 "[--no-default-plugins] [FILE]\n";
}

} // namespace

// @impl 0f87-6b19-659b-9c7b
int main(int argc, char **argv)
{
    std::vector<std::string> dirs;
    bool defaults = true;
    std::string file;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--plugins" && i + 1 < argc)
            dirs.push_back(argv[++i]);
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
    if (!file.empty()) {
        try {
            session.execute("document.open", {{"path", file}});
        } catch (const dp::Error &e) {
            std::cerr << "dpserver: " << e.what() << "\n";
            return 1;
        }
    }
    dp::RpcServer(session).serve(std::cin, std::cout);
    return 0;
}
