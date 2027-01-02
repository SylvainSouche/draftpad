// What of Lua's library could run on past a script's limits, guarded.
#include "ScriptRun.h"

#include <lauxlib.h>

#include <initializer_list>

namespace dp {

namespace {

/// Elements that one call goes through, at most: as many as the memory a
/// script may have holds.
constexpr lua_Integer kLongest = 1 << 24;

/// Calls the function kept as the first upvalue, in this one's place.
int callKept(lua_State *L)
{
    return lua_tocfunction(L, lua_upvalueindex(1))(L);
}

/// A function that takes long on a long text, but not for ever.
int timed(lua_State *L)
{
    checkLimits(L);
    return callKept(L);
}

/// A function that goes through a list to its end. What a list says its
/// length is can be anything, so that only what it holds counts.
int onList(lua_State *L)
{
    checkLimits(L);
    if (lua_type(L, 1) == LUA_TTABLE) {
        if (luaL_getmetafield(L, 1, "__len") != LUA_TNIL)
            return luaL_error(L, "a list with a __len is not changed");
        if (lua_rawlen(L, 1) > lua_Unsigned(kLongest))
            return luaL_error(L, "the list is too long");
    }
    return callKept(L);
}

/// table.move(list, from, to, ...)
int move(lua_State *L)
{
    checkLimits(L);
    const lua_Integer from = luaL_checkinteger(L, 2);
    const lua_Integer to = luaL_checkinteger(L, 3);
    if (to >= from &&
        lua_Unsigned(to) - lua_Unsigned(from) >= lua_Unsigned(kLongest))
        return luaL_error(L, "too many elements to move");
    return callKept(L);
}

/// string.rep(text, n, between)
int repeat(lua_State *L)
{
    checkLimits(L);
    std::size_t size, between = 0;
    luaL_checklstring(L, 1, &size);
    luaL_optlstring(L, 3, "", &between);
    if (size + between == 0) { // Lua repeats nothing n times
        luaL_checkinteger(L, 2);
        lua_pushliteral(L, "");
        return 1;
    }
    return callKept(L);
}

/// setmetatable(table, meta): without __gc, run where no limit is looked at.
int setMeta(lua_State *L)
{
    if (lua_type(L, 2) == LUA_TTABLE) {
        lua_pushliteral(L, "__gc");
        if (lua_rawget(L, 2) != LUA_TNIL)
            return luaL_error(L, "a script's metatable has no __gc");
        lua_pop(L, 1);
    }
    return callKept(L);
}

/// Puts a guard around functions of the table on the top of the stack.
void guard(lua_State *L, std::initializer_list<const char *> names,
           lua_CFunction by)
{
    for (const char *name : names) {
        lua_getfield(L, -1, name);
        lua_pushcclosure(L, by, 1);
        lua_setfield(L, -2, name);
    }
}

// Lua's xpcall runs its handler, and the function of coroutine.wrap the
// closing of its variables, where no limit is looked at.
const char *const kLibrary = R"lua(
local pcall, pack, unpack = pcall, table.pack, table.unpack
local create, resume, error = coroutine.create, coroutine.resume, error
function xpcall(f, handler, ...)
    local r = pack(pcall(f, ...))
    if r[1] then return unpack(r, 1, r.n) end
    return false, handler(r[2])
end
function coroutine.wrap(f)
    local c = create(f)
    return function(...)
        local r = pack(resume(c, ...))
        if r[1] then return unpack(r, 2, r.n) end
        error(r[2], 0)
    end
end
)lua";

} // namespace

// @impl 0f87-6b38-eb2c-e690
void guardLibrary(lua_State *L)
{
    lua_pushglobaltable(L);
    guard(L, {"collectgarbage", "tonumber", "tostring"}, timed);
    guard(L, {"setmetatable"}, setMeta);
    lua_getfield(L, -1, "string");
    guard(L, {"rep"}, repeat);
    guard(L, {"byte", "char", "format", "lower", "pack", "packsize",
              "reverse", "sub", "unpack", "upper"}, timed);
    lua_pop(L, 1);
    lua_getfield(L, -1, "utf8");
    guard(L, {"char", "codepoint", "len", "offset"}, timed);
    lua_pop(L, 1);
    lua_getfield(L, -1, "table");
    guard(L, {"insert", "remove", "sort"}, onList);
    guard(L, {"move"}, move);
    guard(L, {"concat", "pack", "unpack"}, timed);
    lua_pop(L, 1);
    lua_getfield(L, -1, "coroutine");
    // One that a limit ended would close its variables where no limit is
    // looked at.
    guard(L, {"close"}, timed);
    lua_pop(L, 2);
    addPatterns(L);
    if (luaL_dostring(L, kLibrary) != LUA_OK)
        throw Error("internal", lua_tostring(L, -1));
}

} // namespace dp
