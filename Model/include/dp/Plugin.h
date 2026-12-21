/// @file Plugin.h
/// The plugin interface: versioned, with an ABI check.
///
/// A plugin is a shared library named libdpp_<name> that exports
/// dpPluginEntry(), most simply through DP_PLUGIN. Before a plugin
/// registers anything, the loader checks that its API version and its
/// ABI fingerprint match the application's; a plugin that does not
/// match is not loaded.
#pragma once

#include <dp/Export.h>

#include <version>

#include <string>
#include <vector>

namespace dp {
class Registry;
}

/// The version of the plugin API. A plugin built for another version is
/// refused.
// @impl 0f87-6b19-659a-cacf
#define DP_PLUGIN_API_VERSION 6

/// @cond INTERNAL
#define DP_ABI_STR2(x) #x
#define DP_ABI_STR(x) DP_ABI_STR2(x)

#if defined(__clang__)
#  define DP_ABI_COMPILER "clang " __clang_version__
#elif defined(__GNUC__)
#  define DP_ABI_COMPILER "gcc " __VERSION__
#elif defined(_MSC_VER)
#  define DP_ABI_COMPILER "msvc " DP_ABI_STR(_MSC_VER)
#else
#  define DP_ABI_COMPILER "unknown compiler"
#endif

#if defined(_LIBCPP_VERSION)
#  define DP_ABI_STDLIB "libc++ " DP_ABI_STR(_LIBCPP_VERSION) \
      " abi " DP_ABI_STR(_LIBCPP_ABI_VERSION)
#elif defined(__GLIBCXX__)
#  define DP_ABI_STDLIB "libstdc++ " DP_ABI_STR(__GLIBCXX__) \
      " cxx11abi " DP_ABI_STR(_GLIBCXX_USE_CXX11_ABI)
#elif defined(_MSVC_STL_VERSION)
#  define DP_ABI_STDLIB "msvc stl " DP_ABI_STR(_MSVC_STL_VERSION) \
      " idl " DP_ABI_STR(_ITERATOR_DEBUG_LEVEL)
#else
#  define DP_ABI_STDLIB "unknown stdlib"
#endif

#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
#  define DP_ABI_EXC "exceptions"
#else
#  define DP_ABI_EXC "no-exceptions"
#endif

#if defined(__cpp_rtti) || defined(_CPPRTTI)
#  define DP_ABI_RTTI "rtti"
#else
#  define DP_ABI_RTTI "no-rtti"
#endif

#if defined(_WIN64) || defined(__LP64__)
#  define DP_ABI_PTR "64"
#else
#  define DP_ABI_PTR "32"
#endif
/// @endcond

/// The ABI fingerprint of the translation unit that expands it: the
/// compiler and its version, the standard library and its ABI version,
/// the C++ standard, exceptions, RTTI and pointer size.
#define DP_ABI_FINGERPRINT                                              \
    DP_ABI_COMPILER "; " DP_ABI_STDLIB "; c++"                          \
    DP_ABI_STR(__cplusplus) "; " DP_ABI_EXC "; " DP_ABI_RTTI "; ptr"     \
    DP_ABI_PTR

extern "C" {

/// What a plugin tells the loader about itself. Plain C layout, so that
/// it can be read before the ABI is known to match.
struct DpPluginInfo {
    int apiVersion;          ///< DP_PLUGIN_API_VERSION it was built for.
    const char *abi;         ///< DP_ABI_FINGERPRINT it was built with.
    const char *name;        ///< Plugin name.
    const char *version;     ///< Plugin version.
    /// Registers the plugin's types and commands.
    void (*registerAll)(dp::Registry *registry);
};

/// The signature of the entry point every plugin exports.
typedef const DpPluginInfo *(*DpPluginEntryFn)(void);
}

/// Defines a plugin's entry point.
/// @param NAME     the plugin's name, a string literal
/// @param VERSION  the plugin's version, a string literal
/// @param REGISTER a function void(dp::Registry *) registering its types
///                 and commands
#define DP_PLUGIN(NAME, VERSION, REGISTER)                              \
    extern "C" BMK_DLLEXPORT const DpPluginInfo *dpPluginEntry(void)    \
    {                                                                   \
        static const DpPluginInfo info = {DP_PLUGIN_API_VERSION,        \
                                          DP_ABI_FINGERPRINT, NAME,     \
                                          VERSION, REGISTER};           \
        return &info;                                                   \
    }

namespace dp {

/// What happened to one plugin.
struct PluginLoadResult {
    std::string path;    ///< Its file, empty for a linked-in plugin.
    bool loaded = false; ///< True when it registered its content.
    std::string name;    ///< Its name, when it could be read.
    std::string version; ///< Its version, when it could be read.
    std::string error;   ///< Why it was not loaded.
};

/// Finds, checks and loads plugins.
class DP_API PluginLoader {
public:
    /// The application's own ABI fingerprint.
    static const char *abi();

    /// Why a plugin does not match the application, or an empty string
    /// when it does: the helper that keeps a plugin built with another
    /// compiler, standard library or build options from being loaded.
    static std::string mismatch(const DpPluginInfo &info);

    /// Checks a plugin's information, then lets it register.
    static PluginLoadResult registerPlugin(const DpPluginInfo &info,
                                           Registry &registry);

    /// Loads one plugin library.
    static PluginLoadResult load(const std::string &path,
                                 Registry &registry);

    /// Loads every libdpp_* library of a directory.
    static std::vector<PluginLoadResult>
    loadDirectory(const std::string &dir, Registry &registry);
};

} // namespace dp
