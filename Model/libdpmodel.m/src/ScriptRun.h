// What one run of a script keeps beside its Lua state, and its limits.
#pragma once

#include <dp/Error.h>
#include <dp/Script.h>

#include <lauxlib.h>
#include <lua.h>

#include <chrono>
#include <optional>

namespace dp {

class Session;

/// What one run of a script keeps beside its Lua state.
struct ScriptRun {
    using Clock = std::chrono::steady_clock;

    Session *session = nullptr;
    ScriptLimits limits;
    std::size_t used = 0;       ///< Bytes.
    long long count = 0;        ///< Instructions.
    std::size_t steps = 0;      ///< Of a library call, since a look at time.
    Clock::time_point since;    ///< When the script, or a command, began.
    double own = 0, inCommands = 0; ///< Seconds, before that.
    bool running = false;       ///< The script's own code runs.
    bool over = false;          ///< Past a limit: it is to end.
    int arrayRef = LUA_NOREF;
    std::string output;
    const std::string *code = nullptr, *name = nullptr;
    nlohmann::json result;
    std::optional<Error> error;

    /// Whether the script is past a limit, in time too.
    bool past();
};

/// The run a state, or a coroutine of it, belongs to.
ScriptRun &runOf(lua_State *L);

/// Ends a script that is past a limit, with an error that it can catch
/// but that comes back with each instruction after.
void checkLimits(lua_State *L);

/// Puts functions that keep to the limits in the place of those of Lua's
/// library that do not.
void guardLibrary(lua_State *L);

/// Puts in the string table our find, match, gmatch and gsub, which look
/// at the time: Lua's own can take hours within one call.
void addPatterns(lua_State *L);

} // namespace dp
