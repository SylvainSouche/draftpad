// Loading plugins, refused if made for another version of the core.
#include <dp/Error.h>
#include <dp/Plugin.h>
#include <dp/Registry.h>

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <set>

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace dp {

const char *PluginLoader::abi() { return DP_ABI_FINGERPRINT; }

// @impl 0f87-6b19-659a-cacf
std::string PluginLoader::mismatch(const DpPluginInfo &info)
{
    if (info.apiVersion != DP_PLUGIN_API_VERSION)
        return "built for plugin API " +
               std::to_string(info.apiVersion) + ", the application has " +
               std::to_string(DP_PLUGIN_API_VERSION);
    if (!info.abi || std::strcmp(info.abi, abi()) != 0)
        return std::string("built with ABI \"") +
               (info.abi ? info.abi : "") + "\", the application has \"" +
               abi() + "\"";
    if (!info.registerAll)
        return "no registration function";
    return {};
}

PluginLoadResult PluginLoader::registerPlugin(const DpPluginInfo &info,
                                              Registry &registry)
{
    PluginLoadResult r;
    r.name = info.name ? info.name : "";
    r.version = info.version ? info.version : "";
    r.error = mismatch(info);
    if (!r.error.empty())
        return r;
    try {
        info.registerAll(&registry);
        r.loaded = true;
    } catch (const std::exception &e) {
        r.error = std::string("registration failed: ") + e.what();
    }
    return r;
}

// @impl 0f87-6b19-659a-cacf
PluginLoadResult PluginLoader::load(const std::string &path,
                                    Registry &registry)
{
    PluginLoadResult r;
    r.path = path;
    // Never closed: the registry keeps objects whose code lives there.
#ifdef _WIN32
    HMODULE handle = ::LoadLibraryA(path.c_str());
    if (!handle) {
        r.error = "cannot load " + path + " (error " +
                  std::to_string(::GetLastError()) + ")";
        return r;
    }
    auto entry = reinterpret_cast<DpPluginEntryFn>(
        reinterpret_cast<void *>(::GetProcAddress(handle, "dpPluginEntry")));
#else
    void *handle = ::dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!handle) {
        r.error = ::dlerror();
        return r;
    }
    auto entry = reinterpret_cast<DpPluginEntryFn>(
        ::dlsym(handle, "dpPluginEntry"));
#endif
    if (!entry) {
        r.error = "no dpPluginEntry: not a draftpad plugin";
        return r;
    }
    const DpPluginInfo *info = entry();
    if (!info) {
        r.error = "dpPluginEntry returned nothing";
        return r;
    }
    PluginLoadResult checked = registerPlugin(*info, registry);
    checked.path = path;
    return checked;
}

std::vector<PluginLoadResult>
PluginLoader::loadDirectory(const std::string &dir, Registry &registry)
{
    namespace fs = std::filesystem;
    std::vector<PluginLoadResult> results;
    std::set<fs::path> seen;
    std::error_code ec;
    std::vector<fs::path> files;
    for (const auto &e : fs::directory_iterator(dir, ec)) {
        std::string name = e.path().filename().string();
        bool library = name.ends_with(".dylib") ||
                       name.ends_with(".so") || name.ends_with(".dll") ||
                       name.find(".so.") != std::string::npos;
        // libdpp_x.so or .dylib; on Windows, dpp_x.dll.
        bool plugin = name.starts_with("libdpp_") ||
                      (name.starts_with("dpp_") && name.ends_with(".dll"));
        if (plugin && library)
            files.push_back(e.path());
    }
    std::sort(files.begin(), files.end());
    for (const fs::path &f : files) {
        fs::path real = fs::canonical(f, ec);
        if (ec || !seen.insert(real).second)
            continue; // a version symlink to a library already loaded
        results.push_back(load(real.string(), registry));
    }
    return results;
}

} // namespace dp
