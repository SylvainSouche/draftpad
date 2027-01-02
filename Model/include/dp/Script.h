/// @file Script.h
/// Embedded Lua: scripts and macros over the command API.
#pragma once

#include <dp/Export.h>
#include <dp/Id.h>

#include <nlohmann/json.hpp>

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace dp {

class Document;
class Session;

/// The limits a script runs under.
struct ScriptLimits {
    long long instructions = 200'000'000; ///< Lua instructions, at most.
    std::size_t memory = 256u << 20;      ///< Bytes, at most.
    double seconds = 10;        ///< Time of its own, at most.
    double commandSeconds = 600; ///< Time in the commands it runs, at most.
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
///
/// A script past a limit ends, whatever errors it catches. To that end
/// metatables have no __gc, and xpcall runs its handler once the error is
/// caught.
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
/// Strings found in names are written as the Lua expression they map to.
DP_API std::string luaLiteral(
    const nlohmann::json &value,
    const std::map<std::string, std::string> *names = nullptr);

/// The Lua line that runs a command with its parameters.
DP_API std::string luaCall(
    const std::string &command, const nlohmann::json &params,
    const std::map<std::string, std::string> *names = nullptr);

/// Records commands as a Lua macro. A feature a recorded command made,
/// named or not, is referred to afterwards through that command's
/// result (r[3].refs[1]) rather than by its identifier, so that the
/// macro replays on another drawing.
class DP_API MacroRecorder {
public:
    /// Records a command that succeeded, with what it returned and the
    /// features it created: those its result does not give are reached
    /// through the inputs of one it does.
    void record(const std::string &command, const nlohmann::json &params,
                const nlohmann::json &result, const Document &doc,
                const std::vector<Id> &created);
    // @impl 0f87-6b29-60dd-22e2
    /// The number of lines so far.
    std::size_t size() const { return lines_.size(); }
    /// Says that the lines from one on are what an operation did.
    void seal(std::size_t from, std::uint64_t operation);
    /// An operation was undone: its lines leave the macro; redone, they
    /// come back. One the macro does not have changes nothing.
    void undone(std::uint64_t operation);
    void redone(std::uint64_t operation);
    /// The macro, empty when nothing is recorded.
    std::string script() const;

private:
    void learn(const nlohmann::json &v, const std::string &path);

    struct Line {
        std::string result; ///< The variable its result goes to, if any.
        std::string call;
        std::uint64_t operation = 0;
    };
    std::vector<Line> lines_;
    /// What an undo took out: lines, and the names their results gave.
    struct Undone {
        std::vector<Line> lines;
        std::map<std::string, std::string> ids;
    };
    std::map<std::uint64_t, Undone> undone_;
    std::map<std::string, std::string> ids_;
    int results_ = 0;
};

} // namespace dp
