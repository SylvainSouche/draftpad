#include <dp/Error.h>
#include <dp/Script.h>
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
constexpr int kHookEvery = 10000;
char kNull; // its address is dp.null

/// What one run of a script keeps beside its Lua state.
struct Run {
    Session *session = nullptr;
    ScriptLimits limits;
    std::size_t used = 0;
    long long count = 0;
    bool overLimit = false;
    int arrayRef = LUA_NOREF;
    std::string output;
};

Run &runOf(lua_State *L)
{
    return **static_cast<Run **>(lua_getextraspace(L));
}

void *allocate(void *ud, void *ptr, std::size_t osize, std::size_t nsize)
{
    Run &r = *static_cast<Run *>(ud);
    if (!ptr)
        osize = 0; // osize then tells the kind of object
    if (nsize == 0) {
        std::free(ptr);
        r.used -= osize;
        return nullptr;
    }
    if (nsize > osize && r.used - osize + nsize > r.limits.memory) {
        r.overLimit = true;
        return nullptr;
    }
    void *p = std::realloc(ptr, nsize);
    if (p)
        r.used = r.used - osize + nsize;
    return p;
}

void countHook(lua_State *L, lua_Debug *)
{
    Run &r = runOf(L);
    r.count += kHookEvery;
    if (r.count > r.limits.instructions) {
        r.overLimit = true;
        luaL_error(L, "the script ran too long");
    }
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

json toJson(lua_State *L, int idx, int depth = 0)
{
    idx = lua_absindex(L, idx);
    if (depth > kMaxDepth)
        throw Error("bad-value", "a table nested too deep, or a cycle");
    switch (lua_type(L, idx)) {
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
                a.push_back(toJson(L, -1, depth + 1));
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
            o[key] = toJson(L, -1, depth + 1);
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
    Run &r = runOf(L);
    try {
        if (lua_type(L, 1) != LUA_TSTRING)
            throw Error("bad-params", "dp.call takes a command name");
        std::string name = lua_tostring(L, 1);
        json params = lua_isnoneornil(L, 2) ? json::object()
                                            : toJson(L, 2);
        if (params.is_array() && params.empty())
            params = json::object();
        json result = r.session->execute(name, params,
                                         r.session->currentClient());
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
    Run &r = runOf(L);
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

Error scriptError(lua_State *L, int status, const Run &r)
{
    if (r.overLimit || status == LUA_ERRMEM)
        return Error("script-limit", status == LUA_ERRMEM
                                         ? "the script used too much "
                                           "memory"
                                         : "the script ran too long");
    if (lua_istable(L, -1)) {
        lua_getfield(L, -1, "code");
        lua_getfield(L, -2, "message");
        std::string code = lua_isstring(L, -2) ? lua_tostring(L, -2) : "";
        std::string message = lua_isstring(L, -1) ? lua_tostring(L, -1)
                                                  : "";
        lua_pop(L, 2);
        if (!code.empty()) {
            json details;
            lua_getfield(L, -1, "details");
            if (!lua_isnil(L, -1))
                details = toJson(L, -1);
            lua_pop(L, 1);
            return Error(code, message, details);
        }
    }
    const char *msg = lua_tostring(L, -1);
    return Error("script-error", msg ? msg : "the script failed");
}

} // namespace

ScriptEngine::ScriptEngine(Session &session, ScriptLimits limits)
    : session_(session), limits_(limits)
{
}

// @impl 0f87-6b19-993d-5d2a
json ScriptEngine::run(const std::string &code, const std::string &name)
{
    Run r;
    r.session = &session_;
    r.limits = limits_;
    lua_State *L = lua_newstate(allocate, &r);
    if (!L)
        throw Error("script-limit", "cannot start Lua");
    struct Closer {
        lua_State *L;
        ~Closer() { lua_close(L); }
    } closer{L};
    *static_cast<Run **>(lua_getextraspace(L)) = &r;

    // The sandbox: no io, os, package or debug, and no loading of code.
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
    lua_newtable(L);
    r.arrayRef = luaL_ref(L, LUA_REGISTRYINDEX);

    if (luaL_loadbufferx(L, kPrelude, std::strlen(kPrelude), "=dp", "t") !=
        LUA_OK)
        throw Error("internal", lua_tostring(L, -1));
    lua_pushcfunction(L, callCommand);
    lua_pushlightuserdata(L, &kNull);
    lua_rawgeti(L, LUA_REGISTRYINDEX, r.arrayRef);
    if (lua_pcall(L, 3, 0, 0) != LUA_OK)
        throw Error("internal", lua_tostring(L, -1));

    lua_sethook(L, countHook, LUA_MASKCOUNT, kHookEvery);
    int base = lua_gettop(L);
    int status = luaL_loadbufferx(L, code.data(), code.size(),
                                  ("=" + name).c_str(), "t");
    if (status == LUA_OK)
        status = lua_pcall(L, 0, LUA_MULTRET, 0);
    if (status != LUA_OK) {
        Error e = scriptError(L, status, r);
        throw e;
    }
    int results = lua_gettop(L) - base;
    json result;
    if (results == 1) {
        result = toJson(L, -1);
    } else if (results > 1) {
        result = json::array();
        for (int i = base + 1; i <= lua_gettop(L); ++i)
            result.push_back(toJson(L, i));
    }
    return {{"result", result}, {"output", r.output}};
}

std::string luaLiteral(const json &v)
{
    switch (v.type()) {
    case json::value_t::null:
        return "dp.null";
    case json::value_t::string: {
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
            out += (i ? ", " : "") + luaLiteral(v[i]);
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
            out += " = " + luaLiteral(e);
            first = false;
        }
        return out + "}";
    }
    default:
        return v.dump(); // numbers and booleans read the same in Lua
    }
}

std::string luaCall(const std::string &command, const json &params)
{
    auto dot = command.find('.');
    bool ident = dot != std::string::npos;
    for (char c : command)
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_' &&
            c != '.')
            ident = false;
    bool none = params.is_null() || params.empty();
    if (ident && command.find('.', dot + 1) == std::string::npos)
        return "dp." + command + (none ? "()" : luaLiteral(params));
    return "dp.call(" + luaLiteral(command) +
           (none ? "" : ", " + luaLiteral(params)) + ")";
}

} // namespace dp
