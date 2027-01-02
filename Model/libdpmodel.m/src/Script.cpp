// Lua scripts: the commands of the API as functions.
#include "ScriptRun.h"

#include <dp/Document.h>
#include <dp/Session.h>

// Lua built as C++: its errors are exceptions, so destructors run.
#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace dp {

namespace {

using json = nlohmann::json;

constexpr std::size_t kMaxOutput = 1u << 20;
constexpr int kMaxDepth = 100;
constexpr int kHookEvery = 1000;
constexpr std::size_t kMuch = 1u << 16;     // bytes worth a look at time
constexpr std::size_t kMaxValues = 1u << 24; // given to a command, returned
char kNull; // its address is dp.null

void *allocate(void *ud, void *ptr, std::size_t osize, std::size_t nsize)
{
    ScriptRun &r = *static_cast<ScriptRun *>(ud);
    if (!ptr)
        osize = 0; // osize then tells the kind of object
    if (nsize == 0) {
        std::free(ptr);
        r.used -= osize;
        return nullptr;
    }
    if (nsize > osize) {
        if (r.used - osize + nsize > r.limits.memory)
            return nullptr;
        // What makes a long text takes time, and no instruction.
        if (nsize > kMuch && r.running && r.past())
            return nullptr;
    }
    void *p = std::realloc(ptr, nsize);
    if (p)
        r.used = r.used - osize + nsize;
    return p;
}

void countHook(lua_State *L, lua_Debug *)
{
    runOf(L).count += kHookEvery;
    checkLimits(L);
}

double secondsSince(ScriptRun::Clock::time_point t)
{
    return std::chrono::duration<double>(ScriptRun::Clock::now() - t)
        .count();
}

void toLua(lua_State *L, const json &v, int depth = 0)
{
    luaL_checkstack(L, 4, "nested too deep");
    switch (v.type()) {
    case json::value_t::null:
        lua_pushlightuserdata(L, &kNull);
        break;
    case json::value_t::boolean:
        lua_pushboolean(L, v.get<bool>());
        break;
    case json::value_t::number_integer:
        lua_pushinteger(L, v.get<lua_Integer>());
        break;
    case json::value_t::number_unsigned:
        lua_pushinteger(L, static_cast<lua_Integer>(v.get<std::uint64_t>()));
        break;
    case json::value_t::number_float:
        lua_pushnumber(L, v.get<double>());
        break;
    case json::value_t::string: {
        const std::string &s = v.get_ref<const std::string &>();
        lua_pushlstring(L, s.data(), s.size());
        break;
    }
    case json::value_t::array: {
        lua_createtable(L, static_cast<int>(v.size()), 0);
        lua_Integer i = 1;
        for (const json &e : v) {
            toLua(L, e, depth + 1);
            lua_rawseti(L, -2, i++);
        }
        lua_rawgeti(L, LUA_REGISTRYINDEX, runOf(L).arrayRef);
        lua_setmetatable(L, -2);
        break;
    }
    case json::value_t::object:
        lua_createtable(L, 0, static_cast<int>(v.size()));
        for (const auto &[key, e] : v.items()) {
            toLua(L, e, depth + 1);
            lua_setfield(L, -2, key.c_str());
        }
        break;
    default:
        lua_pushnil(L);
    }
}

/// The value at a place of the stack. A table inside two others is
/// written twice: left is how much more can be.
json toJson(lua_State *L, int idx, std::size_t &left, int depth = 0)
{
    idx = lua_absindex(L, idx);
    // Each level keeps a key and a value on Lua's stack, which grows only
    // when asked. Not luaL_checkstack: no pcall may be there to catch it.
    if (depth > kMaxDepth || !lua_checkstack(L, 4))
        throw Error("bad-value", "a table nested too deep, or a cycle");
    const int kind = lua_type(L, idx);
    const std::size_t size =
        1 + (kind == LUA_TSTRING ? lua_rawlen(L, idx) / 16 : 0);
    if (size > left)
        throw Error("bad-value", "a value too large");
    left -= size;
    switch (kind) {
    case LUA_TNIL:
        return nullptr;
    case LUA_TBOOLEAN:
        return lua_toboolean(L, idx) != 0;
    case LUA_TNUMBER:
        if (lua_isinteger(L, idx))
            return static_cast<std::int64_t>(lua_tointeger(L, idx));
        return lua_tonumber(L, idx);
    case LUA_TSTRING: {
        std::size_t n;
        const char *s = lua_tolstring(L, idx, &n);
        return std::string(s, n);
    }
    case LUA_TLIGHTUSERDATA:
        if (lua_touserdata(L, idx) == &kNull)
            return nullptr;
        break;
    case LUA_TTABLE: {
        bool marked = false;
        if (lua_getmetatable(L, idx)) {
            lua_rawgeti(L, LUA_REGISTRYINDEX, runOf(L).arrayRef);
            marked = lua_rawequal(L, -1, -2);
            lua_pop(L, 2);
        }
        lua_Integer n = static_cast<lua_Integer>(lua_rawlen(L, idx));
        lua_Integer keys = 0;
        bool stringKeys = true;
        lua_pushnil(L);
        while (lua_next(L, idx)) {
            ++keys;
            if (lua_type(L, -2) != LUA_TSTRING)
                stringKeys = false;
            lua_pop(L, 1);
        }
        if (marked || (n > 0 && keys == n)) {
            json a = json::array();
            for (lua_Integer i = 1; i <= n; ++i) {
                lua_rawgeti(L, idx, i);
                a.push_back(toJson(L, -1, left, depth + 1));
                lua_pop(L, 1);
            }
            return a;
        }
        if (!stringKeys)
            throw Error("bad-value", "a table is either a list or has "
                                     "string keys");
        json o = json::object();
        lua_pushnil(L);
        while (lua_next(L, idx)) {
            std::string key = lua_tostring(L, -2);
            o[key] = toJson(L, -1, left, depth + 1);
            lua_pop(L, 1);
        }
        return o;
    }
    default:
        break;
    }
    throw Error("bad-value", std::string("a ") + luaL_typename(L, idx) +
                                 " is not data");
}

json toJson(lua_State *L, int idx)
{
    std::size_t left = kMaxValues;
    return toJson(L, idx, left);
}

/// The time a command takes, apart from the script's own.
struct InCommand {
    ScriptRun &run;

    explicit InCommand(ScriptRun &r) : run(r)
    {
        run.own += secondsSince(run.since);
        run.since = ScriptRun::Clock::now();
    }
    InCommand(const InCommand &) = delete;
    InCommand &operator=(const InCommand &) = delete;
    ~InCommand()
    {
        run.inCommands += secondsSince(run.since);
        run.since = ScriptRun::Clock::now();
    }
};

void pushError(lua_State *L, const Error &e)
{
    lua_createtable(L, 0, 3);
    lua_pushstring(L, e.code().c_str());
    lua_setfield(L, -2, "code");
    lua_pushstring(L, e.what());
    lua_setfield(L, -2, "message");
    if (!e.data().is_null()) {
        toLua(L, e.data());
        lua_setfield(L, -2, "details");
    }
}

/// dp.call(name, params): runs a command for the session's client.
int callCommand(lua_State *L)
{
    checkLimits(L);
    ScriptRun &r = runOf(L);
    try {
        if (lua_type(L, 1) != LUA_TSTRING)
            throw Error("bad-params", "dp.call takes a command name");
        std::string name = lua_tostring(L, 1);
        json params = lua_isnoneornil(L, 2) ? json::object()
                                            : toJson(L, 2);
        if (params.is_array() && params.empty())
            params = json::object();
        json result;
        {
            const InCommand timed(r);
            result = r.session->execute(name, params,
                                        r.session->currentClient());
        }
        toLua(L, result);
        return 1;
    } catch (const Error &e) {
        pushError(L, e);
    } catch (const std::exception &e) {
        pushError(L, Error("internal", e.what()));
    }
    return lua_error(L);
}

int print(lua_State *L)
{
    ScriptRun &r = runOf(L);
    int n = lua_gettop(L);
    for (int i = 1; i <= n; ++i) {
        std::size_t len;
        const char *s = luaL_tolstring(L, i, &len);
        if (i > 1)
            r.output += '\t';
        r.output.append(s, len);
        lua_pop(L, 1);
    }
    r.output += '\n';
    if (r.output.size() > kMaxOutput)
        return luaL_error(L, "the script printed too much");
    return 0;
}

// The dp table: dp.call, dp.null, dp.array, and dp.<group>.<command>.
const char *kPrelude = R"lua(
local call, null, arraymt = ...
local function group(name)
    return setmetatable({}, {__index = function(_, command)
        return function(params)
            return call(name .. "." .. command, params)
        end
    end})
end
dp = setmetatable({
    call = call,
    null = null,
    array = function(t) return setmetatable(t or {}, arraymt) end,
}, {__index = function(_, name) return group(name) end})
)lua";

/// A field of the table on the top of the stack, with no metamethod: what
/// reads an error runs no more of the script.
void pushField(lua_State *L, const char *name)
{
    lua_pushstring(L, name);
    lua_rawget(L, -2);
}

/// What ended a script: its error is on the top of the stack.
Error scriptError(lua_State *L, int status, const ScriptRun &r)
{
    if (r.over)
        return Error("script-limit", "the script ran too long");
    if (status == LUA_ERRMEM)
        return Error("script-limit", "the script used too much memory");
    if (lua_istable(L, -1)) {
        pushField(L, "code");
        const char *s = lua_tostring(L, -1);
        const std::string code = s ? s : "";
        lua_pop(L, 1);
        pushField(L, "message");
        s = lua_tostring(L, -1);
        const std::string message = s ? s : "";
        lua_pop(L, 1);
        if (!code.empty()) {
            pushField(L, "details");
            const json details = toJson(L, -1);
            lua_pop(L, 1);
            return Error(code, message, details);
        }
    }
    const char *msg = lua_tostring(L, -1);
    return Error("script-error", msg ? msg : "the script failed");
}

/// Runs the script's code, under its limits.
int runLimited(lua_State *L)
{
    ScriptRun &r = runOf(L);
    r.since = ScriptRun::Clock::now();
    r.running = true;
    lua_sethook(L, countHook, LUA_MASKCOUNT, kHookEvery);
    int status = luaL_loadbufferx(L, r.code->data(), r.code->size(),
                                  ("=" + *r.name).c_str(), "t");
    if (status == LUA_OK)
        status = lua_pcall(L, 0, LUA_MULTRET, 0);
    lua_sethook(L, nullptr, 0, 0);
    r.running = false;
    return status;
}

/// Runs the script and keeps what it returns, or its error. Called by
/// lua_pcall: memory may run out at any time.
int runScript(lua_State *L)
{
    ScriptRun &r = runOf(L);
    try {
        const int status = runLimited(L);
        if (status != LUA_OK) {
            r.error = scriptError(L, status, r);
            return 0;
        }
        const int results = lua_gettop(L);
        if (results == 1) {
            r.result = toJson(L, 1);
        } else if (results > 1) {
            std::size_t left = kMaxValues;
            r.result = json::array();
            for (int i = 1; i <= results; ++i)
                r.result.push_back(toJson(L, i, left));
        }
    } catch (const Error &e) {
        r.error = e;
    }
    return 0;
}

/// Opens the library of a script: no io, os, package or debug, and no
/// loading of code.
void openLibrary(lua_State *L)
{
    static const luaL_Reg libs[] = {{LUA_GNAME, luaopen_base},
                                    {LUA_STRLIBNAME, luaopen_string},
                                    {LUA_TABLIBNAME, luaopen_table},
                                    {LUA_MATHLIBNAME, luaopen_math},
                                    {LUA_UTF8LIBNAME, luaopen_utf8},
                                    {LUA_COLIBNAME, luaopen_coroutine}};
    for (const luaL_Reg &lib : libs) {
        luaL_requiref(L, lib.name, lib.func, 1);
        lua_pop(L, 1);
    }
    for (const char *unsafe : {"dofile", "loadfile", "load", "require"}) {
        lua_pushnil(L);
        lua_setglobal(L, unsafe);
    }
    lua_pushcfunction(L, print);
    lua_setglobal(L, "print");
    guardLibrary(L);
    lua_newtable(L);
    runOf(L).arrayRef = luaL_ref(L, LUA_REGISTRYINDEX);
    if (luaL_loadbufferx(L, kPrelude, std::strlen(kPrelude), "=dp", "t") !=
        LUA_OK)
        throw Error("internal", lua_tostring(L, -1));
    lua_pushcfunction(L, callCommand);
    lua_pushlightuserdata(L, &kNull);
    lua_rawgeti(L, LUA_REGISTRYINDEX, runOf(L).arrayRef);
    if (lua_pcall(L, 3, 0, 0) != LUA_OK)
        throw Error("internal", lua_tostring(L, -1));
}

} // namespace

ScriptRun &runOf(lua_State *L)
{
    return **static_cast<ScriptRun **>(lua_getextraspace(L));
}

bool ScriptRun::past()
{
    over = over || count > limits.instructions ||
           own + secondsSince(since) > limits.seconds ||
           inCommands > limits.commandSeconds;
    return over;
}

// @impl 0f87-6b38-eb2c-e690
void checkLimits(lua_State *L)
{
    if (!runOf(L).past())
        return;
    // At each instruction from now on: caught, it comes back.
    lua_sethook(L, countHook, LUA_MASKCOUNT, 1);
    luaL_error(L, "the script ran too long");
}

ScriptEngine::ScriptEngine(Session &session, ScriptLimits limits)
    : session_(session), limits_(limits)
{
}

// @impl 0f87-6b19-993d-5d2a
json ScriptEngine::run(const std::string &code, const std::string &name)
{
    ScriptRun r;
    r.session = &session_;
    r.limits = limits_;
    r.code = &code;
    r.name = &name;
    lua_State *L = lua_newstate(allocate, &r);
    if (!L)
        throw Error("script-limit", "cannot start Lua");
    struct Closer {
        lua_State *L;
        ~Closer() { lua_close(L); }
    } closer{L};
    *static_cast<ScriptRun **>(lua_getextraspace(L)) = &r;
    openLibrary(L);
    lua_pushcfunction(L, runScript);
    if (lua_pcall(L, 0, 0, 0) != LUA_OK)
        throw Error("script-limit", "the script used too much memory");
    if (r.error)
        throw *r.error;
    return {{"result", r.result}, {"output", r.output}};
}

std::string luaLiteral(const json &v,
                       const std::map<std::string, std::string> *names)
{
    switch (v.type()) {
    case json::value_t::null:
        return "dp.null";
    case json::value_t::string: {
        if (names) {
            auto it = names->find(v.get_ref<const std::string &>());
            if (it != names->end())
                return it->second;
        }
        std::string out = "\"";
        for (unsigned char c : v.get_ref<const std::string &>()) {
            switch (c) {
            case '"':
                out += "\\\"";
                break;
            case '\\':
                out += "\\\\";
                break;
            case '\n':
                out += "\\n";
                break;
            case '\r':
                out += "\\r";
                break;
            case '\t':
                out += "\\t";
                break;
            default:
                if (c < 0x20 || c == 0x7f) {
                    char buf[8];
                    std::snprintf(buf, sizeof buf, "\\%03d", c);
                    out += buf;
                } else {
                    out += static_cast<char>(c);
                }
            }
        }
        return out + "\"";
    }
    case json::value_t::array: {
        if (v.empty())
            return "dp.array{}";
        std::string out = "{";
        for (std::size_t i = 0; i < v.size(); ++i)
            out += (i ? ", " : "") + luaLiteral(v[i], names);
        return out + "}";
    }
    case json::value_t::object: {
        std::string out = "{";
        bool first = true;
        for (const auto &[key, e] : v.items()) {
            bool ident = !key.empty() &&
                         (std::isalpha(static_cast<unsigned char>(key[0])) ||
                          key[0] == '_');
            for (char c : key)
                if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_')
                    ident = false;
            out += first ? "" : ", ";
            out += ident ? key : "[" + luaLiteral(key) + "]";
            out += " = " + luaLiteral(e, names);
            first = false;
        }
        return out + "}";
    }
    default:
        return v.dump(); // numbers and booleans read the same in Lua
    }
}

std::string luaCall(const std::string &command, const json &params,
                    const std::map<std::string, std::string> *names)
{
    auto dot = command.find('.');
    bool ident = dot != std::string::npos;
    for (char c : command)
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_' &&
            c != '.')
            ident = false;
    bool none = params.is_null() || params.empty();
    if (ident && command.find('.', dot + 1) == std::string::npos)
        return "dp." + command + (none ? "()" : luaLiteral(params, names));
    return "dp.call(" + luaLiteral(command) +
           (none ? "" : ", " + luaLiteral(params, names)) + ")";
}

// @impl 0f87-6b19-a2ea-c5da
void MacroRecorder::record(const std::string &command, const json &params,
                           const json &result, const Document &doc,
                           const std::vector<Id> &created)
{
    std::string call = luaCall(command, params, &ids_);
    std::size_t known = ids_.size();
    std::string var = "r[" + std::to_string(results_ + 1) + "]";
    learn(result, var);
    // What the result does not give: an input of a feature it does.
    for (bool progress = true; progress;) {
        progress = false;
        for (Id id : created) {
            std::string sid = idToString(id);
            if (ids_.count(sid))
                continue;
            for (const auto &[fid, f] : doc.features()) {
                auto known = ids_.find(idToString(fid));
                if (known == ids_.end())
                    continue;
                for (std::size_t k = 0; k < f.refs.size(); ++k)
                    if (f.refs[k].id == id && f.refs[k].vertex.empty()) {
                        ids_.emplace(sid, "dp.feature.get{id = " +
                                              known->second + "}.refs[" +
                                              std::to_string(k + 1) + "]");
                        progress = true;
                        break;
                    }
                if (ids_.count(sid))
                    break;
            }
        }
    }
    if (ids_.size() == known) {
        lines_.push_back({"", call});
        return;
    }
    ++results_;
    lines_.push_back({var, call});
}

void MacroRecorder::learn(const json &v, const std::string &path)
{
    if (v.is_string()) {
        // An identifier: a long string of digits, new to the macro.
        const std::string &s = v.get_ref<const std::string &>();
        if (s.size() >= 10 &&
            s.find_first_not_of("0123456789") == std::string::npos)
            ids_.emplace(s, path);
    } else if (v.is_array()) {
        for (std::size_t i = 0; i < v.size(); ++i)
            learn(v[i], path + "[" + std::to_string(i + 1) + "]");
    } else if (v.is_object()) {
        for (const auto &[key, e] : v.items()) {
            bool ident = !key.empty() &&
                         !std::isdigit(static_cast<unsigned char>(key[0]));
            for (char c : key)
                if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_')
                    ident = false;
            if (ident) // not the keys of maps such as solve states
                learn(e, path + "." + key);
        }
    }
}

// @impl 0f87-6b29-60dd-22e2
void MacroRecorder::seal(std::size_t from, std::uint64_t operation)
{
    for (std::size_t i = from; i < lines_.size(); ++i)
        lines_[i].operation = operation;
}

void MacroRecorder::undone(std::uint64_t operation)
{
    std::vector<Line> kept;
    Undone gone;
    // Whether a text refers to the result of a line that is gone.
    auto refers = [&](const std::string &text) {
        for (const Line &g : gone.lines)
            if (!g.result.empty() &&
                text.find(g.result) != std::string::npos)
                return true;
        return false;
    };
    for (Line &line : lines_) {
        // A copy of what is gone goes too: it is no operation itself.
        bool goes = line.operation == operation || refers(line.call);
        (goes ? gone.lines : kept).push_back(std::move(line));
    }
    lines_ = std::move(kept);
    if (gone.lines.empty())
        return;
    // What was there before is called by its identifier again.
    for (auto it = ids_.begin(); it != ids_.end();)
        if (refers(it->second)) {
            gone.ids.insert(*it);
            it = ids_.erase(it);
        } else {
            ++it;
        }
    undone_[operation] = std::move(gone);
}

void MacroRecorder::redone(std::uint64_t operation)
{
    auto it = undone_.find(operation);
    if (it == undone_.end())
        return;
    for (Line &line : it->second.lines)
        lines_.push_back(std::move(line));
    for (const auto &[id, name] : it->second.ids)
        ids_[id] = name;
    undone_.erase(it);
}

std::string MacroRecorder::script() const
{
    std::string head, out;
    for (const Line &line : lines_) {
        if (!line.result.empty()) {
            head = "local r = {}\n";
            out += line.result + " = ";
        }
        out += line.call + "\n";
    }
    return head + out;
}

} // namespace dp
