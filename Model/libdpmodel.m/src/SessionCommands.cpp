// The commands of a session: leases and branches, scripts and macros.
#include "CoreCommands.h"

#include <dp/CommandArgs.h>
#include <dp/Document.h>
#include <dp/Error.h>
#include <dp/Registry.h>
#include <dp/Schema.h>
#include <dp/Script.h>
#include <dp/Session.h>

namespace dp {

namespace arg = schema;

namespace {

json leaseStatus(Session &s, const json & = {})
{
    json j = {{"client", s.currentClient()}, {"version", s.version()}};
    if (const auto &l = s.lease())
        j["lease"] = {{"client", l->client},
                      {"class", leaseClassName(l->kind)},
                      {"scope", leaseScopeName(l->scope)},
                      {"extensions", l->extensions},
                      {"mine", l->client == s.currentClient()}};
    else
        j["lease"] = nullptr;
    j["waiting"] = s.waiting();
    if (const Branch *b = s.branch())
        j["branch"] = {{"pending", b->pending.size()},
                       {"stale", s.stale(*b)}};
    return j;
}

/// lease.request
json requestLease(Session &s, const json &p)
{
    bool granted = s.requestLease(
        leaseClassFromName(p.value("class", "first")),
        leaseScopeFromName(p.value("scope", "model")));
    json j = leaseStatus(s);
    j["granted"] = granted;
    return j;
}

/// lease.extend
json extendLease(Session &s, const json &)
{
    s.extendLease();
    return leaseStatus(s);
}

/// lease.release
json releaseLease(Session &s, const json &)
{
    s.releaseLease();
    return leaseStatus(s);
}

/// lease.commit
json commitBranch(Session &s, const json &)
{
    std::size_t n = s.commit();
    json j = leaseStatus(s);
    j["committed"] = n;
    return j;
}

/// lease.discard
json discardBranch(Session &s, const json &)
{
    s.discard();
    return leaseStatus(s);
}

/// script.run
json runScript(Session &s, const json &p)
{
    return ScriptEngine(s).run(required(p, "code"),
                               p.value("name", "script"));
}

/// script.query
json queryScript(Session &s, const json &p)
{
    struct ReadOnly {
        Session &s;
        ~ReadOnly() { s.setReadOnly(false); }
    } guard{s};
    s.setReadOnly(true);
    return ScriptEngine(s).run(required(p, "code"),
                               p.value("name", "query"));
}

/// macro.start
json startMacro(Session &s, const json &)
{
    s.startMacro();
    return json::object();
}

// @impl 0f87-6b29-60dd-3a93
/// macro.status
json macroStatus(Session &s, const json &)
{
    const MacroRecorder *m = s.macro();
    return json{{"recording", m != nullptr},
                {"script", m ? m->script() : std::string()}};
}

/// macro.stop
json stopMacro(Session &s, const json &)
{
    return json{{"script", s.stopMacro()}};
}

} // namespace

// @impl 0f87-6b19-952a-7acb
void addLeaseCommands(Registry &r)
{
    r.addCommand(
        "lease.request",
        "Asks for the lease to change the drawing: first class works on the "
        "main branch, committing each change; servant works on its own branch "
        "until lease.commit. Granted at once if free, otherwise queued, first "
        "in, first out",
        arg::object({{"class", arg::oneOf({"first", "servant"},
                         "Which: first, the default, or servant")},
                     {"scope", arg::oneOf({"model", "gui", "both"},
                         "What it covers: the model (the default), the window "
                         "of a running draftpad, or both")}}),
        Access::State, requestLease);
    r.addCommand(
        "lease.extend",
        "Extends the lease; refused past the configured number of extensions "
        "while others wait",
        arg::object(), Access::State, extendLease);
    r.addCommand(
        "lease.release",
        "Gives the lease up; uncommitted changes stay on the branch",
        arg::object(), Access::State, releaseLease);
    r.addCommand(
        "lease.commit",
        "Commits the branch's changes to the main branch; refused when the "
        "main branch changed since the branch started",
        arg::object(), Access::State, commitBranch);
    r.addCommand(
        "lease.discard", "Drops the branch's uncommitted changes",
        arg::object(), Access::State, discardBranch);
    r.addCommand(
        "lease.status",
        "Who holds the lease, who waits, and this client's branch",
        arg::object(), Access::Reads, leaseStatus);
}

// @impl 0f87-6b19-993d-5d2a
void addScriptCommands(Registry &r)
{
    r.addCommand(
        "script.run",
        "Runs a Lua script, sandboxed, as one undoable change: "
        "dp.<group>.<command>{params} or dp.call(name, params) runs a command; "
        "a failing script changes nothing",
        arg::object({{"code", arg::text("The script")},
                     {"name", arg::text("What to call it in messages")}},
                    {"code"}),
        Access::Edits, runScript);
    r.addCommand(
        "script.query",
        "Runs a Lua script that only reads the drawing; no lease needed",
        arg::object({{"code", arg::text("The script")},
                     {"name", arg::text("What to call it in messages")}},
                    {"code"}),
        Access::Reads, queryScript);
    r.addCommand(
        "macro.start", "Starts recording this client's changes as a Lua macro",
        arg::object(), Access::State, startMacro);
    r.addCommand(
        "macro.status",
        "Whether this client's changes are being recorded, and the macro so "
        "far, empty when nothing is recorded yet",
        arg::object(), Access::Reads, macroStatus);
    r.addCommand(
        "macro.stop",
        "Stops recording and returns the macro, a Lua script that script.run "
        "replays",
        arg::object(), Access::State, stopMacro);
}

} // namespace dp
