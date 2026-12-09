/// @file Script.h
/// Embedded Lua: scripts and macros over the command API.
#pragma once

#include <dp/Export.h>

#include <nlohmann/json.hpp>

#include <string>

namespace dp {

class Session;

/// The limits a script runs under.
struct ScriptLimits {
    long long instructions = 200'000'000; ///< Lua instructions, at most.
    std::size_t memory = 256u << 20;      ///< Bytes, at most.
};

/// Runs Lua scripts for the current client of a session.
///
/// A script runs sandboxed, in a state of its own: it has the base,
/// string, table, math, utf8 and coroutine libraries, without io, os,
/// package, debug or any way to load code from files, so it reaches
/// files only through the commands. It sees the commands as functions:
/// dp.feature.create{type = "point", params = {0, 0}} runs
/// "feature.create", returning its result as a table, and dp.call(name,
/// params) runs any of them. A failing command raises an error, a table
/// {code = ..., message = ...} that pcall can catch. dp.null stands for
/// JSON null, and dp.array{...} marks a table as an array even when
/// empty. print() writes to the script's output.
class DP_API ScriptEngine {
public:
    explicit ScriptEngine(Session &session, ScriptLimits limits = {});

    /// Runs a script; the commands it calls run for the session's
    /// current client.
    /// @param code  the Lua source
    /// @param name  the name it is reported under
    /// @return {"result": what it returned, "output": what it printed}
    /// @throws dp::Error the code of the error it raised, or
    ///         "script-error", "script-limit"
    nlohmann::json run(const std::string &code,
                       const std::string &name = "script");

private:
    Session &session_;
    ScriptLimits limits_;
};

/// A Lua literal for a JSON value, as macros write command parameters.
DP_API std::string luaLiteral(const nlohmann::json &value);

/// The Lua line that runs a command with its parameters.
DP_API std::string luaCall(const std::string &command,
                           const nlohmann::json &params);

} // namespace dp
