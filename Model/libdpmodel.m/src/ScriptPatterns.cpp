// The patterns of Lua's string library, matched with an eye on the time:
// one call of Lua's own can take hours, and nothing stops it.
#include "ScriptRun.h"

#include <lauxlib.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <string_view>

namespace dp {

namespace {

constexpr int kMaxCaptures = 32;
constexpr int kMaxNesting = 200;
constexpr std::size_t kStepsALook = 1u << 14;
constexpr std::ptrdiff_t kOpen = -1, kPosition = -2;
constexpr char kEscape = '%';

/// Counts work done, and looks at the time now and then.
void work(lua_State *L, std::size_t steps)
{
    ScriptRun &r = runOf(L);
    r.steps += steps;
    if (r.steps < kStepsALook)
        return;
    r.steps = 0;
    checkLimits(L);
}

unsigned char byte(char c) { return static_cast<unsigned char>(c); }

/// Whether a character is of a class: %a, %d... or the character itself.
bool isOfClass(unsigned char c, unsigned char kind)
{
    bool in = false;
    switch (std::tolower(kind)) {
    case 'a': in = std::isalpha(c); break;
    case 'c': in = std::iscntrl(c); break;
    case 'd': in = std::isdigit(c); break;
    case 'g': in = std::isgraph(c); break;
    case 'l': in = std::islower(c); break;
    case 'p': in = std::ispunct(c); break;
    case 's': in = std::isspace(c); break;
    case 'u': in = std::isupper(c); break;
    case 'w': in = std::isalnum(c); break;
    case 'x': in = std::isxdigit(c); break;
    default: return kind == c;
    }
    return std::isupper(kind) ? !in : in;
}

/// One pattern on one text.
class Matcher {
public:
    Matcher(lua_State *L, std::string_view text, std::string_view pattern)
        : L_(L), begin_(text.data()), end_(begin_ + text.size()),
          pattern_(pattern.data()), patternEnd_(pattern_ + pattern.size())
    {
    }

    /// Where a match that starts at a place ends, or null.
    const char *at(const char *s)
    {
        level_ = 0;
        return match(s, pattern_);
    }

    int captures() const { return level_; }

    /// Pushes a capture, or the whole match when there is none.
    void push(int i, const char *s, const char *e)
    {
        if (i >= level_) {
            if (i != 0)
                luaL_error(L_, "invalid capture index %%%d", i + 1);
            lua_pushlstring(L_, s, std::size_t(e - s));
            return;
        }
        const Capture &c = captures_[i];
        if (c.size == kOpen)
            luaL_error(L_, "unfinished capture");
        if (c.size == kPosition)
            lua_pushinteger(L_, c.from - begin_ + 1);
        else
            lua_pushlstring(L_, c.from, std::size_t(c.size));
    }

    /// Pushes all captures; the whole match, if asked, when there is none.
    int pushAll(const char *s, const char *e, bool whole)
    {
        const int n = level_ == 0 && whole ? 1 : level_;
        luaL_checkstack(L_, n, "too many captures");
        for (int i = 0; i < n; ++i)
            push(i, s, e);
        return n;
    }

private:
    struct Capture {
        const char *from;
        std::ptrdiff_t size;
    };

    lua_State *L_;
    const char *begin_, *end_, *pattern_, *patternEnd_;
    int level_ = 0, nesting_ = 0;
    Capture captures_[kMaxCaptures];

    /// The end of the single character, class or set at p.
    const char *itemEnd(const char *p)
    {
        const char first = *p++;
        if (first == kEscape) {
            if (p == patternEnd_)
                luaL_error(L_, "malformed pattern (ends with '%%')");
            return p + 1;
        }
        if (first != '[')
            return p;
        if (p < patternEnd_ && *p == '^')
            ++p;
        const char *from = p;
        do { // a ']' that comes first is one of the set
            if (p < patternEnd_ && *p++ == kEscape && p < patternEnd_)
                ++p;
            if (p >= patternEnd_)
                luaL_error(L_, "malformed pattern (missing ']')");
        } while (*p != ']');
        work(L_, std::size_t(p - from));
        return p + 1;
    }

    /// Whether a character is in the set from p, its '[', to its ']'.
    bool isInSet(unsigned char c, const char *p, const char *last)
    {
        work(L_, std::size_t(last - p) / 8);
        bool in = true;
        if (p[1] == '^') {
            in = false;
            ++p;
        }
        while (++p < last) {
            if (*p == kEscape) {
                ++p;
                if (isOfClass(c, byte(*p)))
                    return in;
            } else if (p[1] == '-' && p + 2 < last) {
                p += 2;
                if (byte(p[-2]) <= c && c <= byte(*p))
                    return in;
            } else if (byte(*p) == c) {
                return in;
            }
        }
        return !in;
    }

    /// Whether the character at s is what the item from p to e takes.
    bool takes(const char *s, const char *p, const char *e)
    {
        work(L_, 1);
        if (s >= end_)
            return false;
        switch (*p) {
        case '.':
            return true;
        case kEscape:
            return isOfClass(byte(*s), byte(p[1]));
        case '[':
            return isInSet(byte(*s), p, e - 1);
        default:
            return *p == *s;
        }
    }

    /// %b: from an opening character to the one that closes it.
    const char *balance(const char *s, const char *p)
    {
        if (p + 1 >= patternEnd_)
            luaL_error(L_, "malformed pattern (missing arguments to '%%b')");
        if (s >= end_ || *s != *p)
            return nullptr;
        for (int depth = 1; ++s < end_;) {
            work(L_, 1);
            if (*s == p[1]) {
                if (--depth == 0)
                    return s + 1;
            } else if (*s == *p) {
                ++depth;
            }
        }
        return nullptr;
    }

    /// As many of the item as leave the rest a match: *, +.
    const char *most(const char *s, const char *p, const char *e)
    {
        const char *last = s;
        while (takes(last, p, e))
            ++last;
        for (;; --last) {
            if (const char *end = match(last, e + 1))
                return end;
            if (last == s)
                return nullptr;
        }
    }

    /// As few of the item as leave the rest a match: -.
    const char *fewest(const char *s, const char *p, const char *e)
    {
        for (;; ++s) {
            if (const char *end = match(s, e + 1))
                return end;
            if (!takes(s, p, e))
                return nullptr;
        }
    }

    const char *openCapture(const char *s, const char *p, std::ptrdiff_t size)
    {
        if (level_ >= kMaxCaptures)
            luaL_error(L_, "too many captures");
        captures_[level_++] = {s, size};
        const char *end = match(s, p);
        if (!end)
            --level_;
        return end;
    }

    const char *closeCapture(const char *s, const char *p)
    {
        int i = level_ - 1;
        while (i >= 0 && captures_[i].size != kOpen)
            --i;
        if (i < 0)
            luaL_error(L_, "invalid pattern capture");
        captures_[i].size = s - captures_[i].from;
        const char *end = match(s, p);
        if (!end)
            captures_[i].size = kOpen;
        return end;
    }

    /// %1 to %9: what a capture took, again.
    const char *again(const char *s, char digit)
    {
        const int i = digit - '1';
        if (i < 0 || i >= level_ || captures_[i].size == kOpen)
            luaL_error(L_, "invalid capture index %%%d", i + 1);
        const std::ptrdiff_t size = captures_[i].size;
        if (size == kPosition)
            return nullptr; // as Lua: a place is no text
        work(L_, std::size_t(size) / 64);
        if (end_ - s < size ||
            std::memcmp(captures_[i].from, s, std::size_t(size)) != 0)
            return nullptr;
        return s + size;
    }

    /// %f: between a character out of the set and one in it.
    bool isFrontier(const char *s, const char *p, const char *e)
    {
        const unsigned char before = s == begin_ ? 0 : byte(s[-1]);
        const unsigned char after = s == end_ ? 0 : byte(*s);
        return !isInSet(before, p, e - 1) && isInSet(after, p, e - 1);
    }

    const char *match(const char *s, const char *p)
    {
        if (++nesting_ > kMaxNesting)
            luaL_error(L_, "pattern too complex");
        s = matchFrom(s, p);
        --nesting_;
        return s;
    }

    /// Goes along both for as long as there is one way to.
    const char *matchFrom(const char *s, const char *p)
    {
        while (p != patternEnd_) {
            work(L_, 1);
            const bool more = p + 1 < patternEnd_;
            if (*p == '(')
                return more && p[1] == ')' ? openCapture(s, p + 2, kPosition)
                                           : openCapture(s, p + 1, kOpen);
            if (*p == ')')
                return closeCapture(s, p + 1);
            if (*p == '$' && !more)
                return s == end_ ? s : nullptr;
            const char kind = *p == kEscape && more ? p[1] : '\0';
            if (kind == 'b') {
                s = balance(s, p + 2);
                p += 4;
            } else if (kind == 'f') {
                p += 2;
                if (p >= patternEnd_ || *p != '[')
                    luaL_error(L_, "missing '[' after '%%f' in pattern");
                const char *e = itemEnd(p);
                if (!isFrontier(s, p, e))
                    return nullptr;
                p = e;
            } else if (std::isdigit(byte(kind))) {
                s = again(s, kind);
                p += 2;
            } else {
                const char *e = itemEnd(p);
                const char how = e < patternEnd_ ? *e : '\0';
                if (how == '*')
                    return most(s, p, e);
                if (how == '-')
                    return fewest(s, p, e);
                const bool taken = takes(s, p, e);
                if (how == '+')
                    return taken ? most(s + 1, p, e) : nullptr;
                if (how == '?') {
                    if (taken)
                        if (const char *end = match(s + 1, e + 1))
                            return end;
                    p = e + 1;
                    continue;
                }
                s = taken ? s + 1 : nullptr;
                p = e;
            }
            if (!s)
                return nullptr;
        }
        return s;
    }
};

std::string_view textAt(lua_State *L, int i)
{
    std::size_t n;
    const char *s = luaL_checklstring(L, i, &n);
    return {s, n};
}

/// Where a search starts, from 0: argument i, from 1 or from the end.
std::size_t startAt(lua_State *L, int i, std::size_t size)
{
    const lua_Integer at = luaL_optinteger(L, i, 1);
    if (at > 0)
        return std::size_t(at) - 1;
    if (at == 0 || at < -static_cast<lua_Integer>(size))
        return 0;
    return size + std::size_t(at);
}

/// Where a text comes in another from a place on, or null.
const char *findPlain(lua_State *L, std::string_view text,
                      std::string_view what, std::size_t from)
{
    if (what.empty())
        return text.data() + from;
    const char *s = text.data() + from, *end = text.data() + text.size();
    while (std::size_t(end - s) >= what.size()) {
        const std::size_t room = std::size_t(end - s) - what.size() + 1;
        const void *p = std::memchr(s, what.front(), room);
        if (!p)
            return nullptr;
        s = static_cast<const char *>(p);
        if (std::memcmp(s, what.data(), what.size()) == 0)
            return s;
        work(L, 1 + what.size() / 64);
        ++s;
    }
    return nullptr;
}

/// string.find and string.match
int search(lua_State *L, bool find)
{
    const std::string_view text = textAt(L, 1);
    std::string_view pattern = textAt(L, 2);
    const std::size_t from = startAt(L, 3, text.size());
    if (from > text.size()) {
        luaL_pushfail(L);
        return 1;
    }
    if (find && (lua_toboolean(L, 4) ||
                 pattern.find_first_of("^$*+?.([%-") == pattern.npos)) {
        const char *s = findPlain(L, text, pattern, from);
        if (!s) {
            luaL_pushfail(L);
            return 1;
        }
        lua_pushinteger(L, s - text.data() + 1);
        lua_pushinteger(L, s - text.data() +
                               static_cast<lua_Integer>(pattern.size()));
        return 2;
    }
    const bool anchored = pattern.starts_with('^');
    if (anchored)
        pattern.remove_prefix(1);
    Matcher m(L, text, pattern);
    const char *end = text.data() + text.size();
    for (const char *s = text.data() + from; s <= end; ++s) {
        if (const char *e = m.at(s)) {
            if (!find)
                return m.pushAll(s, e, true);
            lua_pushinteger(L, s - text.data() + 1);
            lua_pushinteger(L, e - text.data());
            return 2 + m.pushAll(s, e, false);
        }
        if (anchored)
            break;
    }
    luaL_pushfail(L);
    return 1;
}

int find(lua_State *L) { return search(L, true); }
int match(lua_State *L) { return search(L, false); }

/// The next match of string.gmatch: its text, its pattern, the place to go
/// on from and the end of the last match (-1: none) are its upvalues.
int nextMatch(lua_State *L)
{
    const std::string_view text = textAt(L, lua_upvalueindex(1));
    Matcher m(L, text, textAt(L, lua_upvalueindex(2)));
    const lua_Integer last = lua_tointeger(L, lua_upvalueindex(4));
    const char *end = text.data() + text.size();
    for (const char *s = text.data() +
                         lua_tointeger(L, lua_upvalueindex(3));
         s <= end; ++s) {
        const char *e = m.at(s);
        if (e && e - text.data() != last) {
            lua_pushinteger(L, e - text.data());
            lua_copy(L, -1, lua_upvalueindex(3));
            lua_replace(L, lua_upvalueindex(4));
            return m.pushAll(s, e, true);
        }
    }
    return 0;
}

int gmatch(lua_State *L)
{
    const std::size_t size = textAt(L, 1).size();
    textAt(L, 2);
    const std::size_t from = startAt(L, 3, size);
    lua_settop(L, 2);
    lua_pushinteger(L, static_cast<lua_Integer>(
                           from > size ? size + 1 : from));
    lua_pushinteger(L, -1);
    lua_pushcclosure(L, nextMatch, 4);
    return 1;
}

/// Adds to out the text on the top of the stack, and pops it.
void take(lua_State *L, std::string &out)
{
    std::size_t n;
    const char *s = lua_tolstring(L, -1, &n);
    if (out.size() + n > runOf(L).limits.memory)
        luaL_error(L, "not enough memory");
    out.append(s, n);
    work(L, n / 64);
    lua_pop(L, 1);
}

/// What the replacement text of string.gsub makes of a match.
void replaceByText(lua_State *L, Matcher &m, std::string &out,
                   const char *s, const char *e)
{
    const std::string_view by = textAt(L, 3);
    for (std::size_t i = 0; i < by.size(); ++i) {
        const std::size_t at = std::min(by.find(kEscape, i), by.size());
        lua_pushlstring(L, by.data() + i, at - i);
        take(L, out);
        i = at + 1;
        if (at == by.size())
            return;
        const char c = i < by.size() ? by[i] : '\0';
        if (c == kEscape) {
            out += kEscape;
            continue;
        }
        if (!std::isdigit(byte(c)))
            luaL_error(L, "invalid use of '%%' in replacement string");
        if (c == '0') {
            lua_pushlstring(L, s, std::size_t(e - s));
        } else {
            if (c - '1' >= std::max(m.captures(), 1))
                luaL_error(L, "invalid capture index %%%d", c - '0');
            m.push(c - '1', s, e);
        }
        take(L, out);
    }
}

/// Adds what takes the place of a match, by a text, a table or a function.
void replace(lua_State *L, Matcher &m, std::string &out, const char *s,
             const char *e)
{
    const int kind = lua_type(L, 3);
    if (kind == LUA_TNUMBER || kind == LUA_TSTRING)
        return replaceByText(L, m, out, s, e);
    if (kind == LUA_TFUNCTION) {
        lua_pushvalue(L, 3);
        lua_call(L, m.pushAll(s, e, true), 1);
    } else {
        m.push(0, s, e);
        lua_gettable(L, 3);
    }
    if (!lua_toboolean(L, -1)) { // it stays
        lua_pop(L, 1);
        lua_pushlstring(L, s, std::size_t(e - s));
    } else if (!lua_isstring(L, -1)) {
        luaL_error(L, "invalid replacement value (a %s)",
                   luaL_typename(L, -1));
    }
    take(L, out);
}

int gsub(lua_State *L)
{
    const std::string_view text = textAt(L, 1);
    std::string_view pattern = textAt(L, 2);
    const int kind = lua_type(L, 3);
    luaL_argexpected(L,
                     kind == LUA_TNUMBER || kind == LUA_TSTRING ||
                         kind == LUA_TFUNCTION || kind == LUA_TTABLE,
                     3, "string/function/table");
    const lua_Integer most = luaL_optinteger(
        L, 4, static_cast<lua_Integer>(text.size()) + 1);
    lua_settop(L, 4);
    const bool anchored = pattern.starts_with('^');
    if (anchored)
        pattern.remove_prefix(1);
    Matcher m(L, text, pattern);
    std::string out;
    const char *s = text.data(), *end = s + text.size(), *last = nullptr;
    lua_Integer n = 0;
    while (n < most) {
        const char *e = m.at(s);
        if (e && e != last) {
            ++n;
            replace(L, m, out, s, e);
            s = last = e;
        } else if (s < end) {
            out += *s++;
        } else {
            break;
        }
        if (anchored)
            break;
    }
    lua_pushlstring(L, s, std::size_t(end - s));
    take(L, out);
    lua_pushlstring(L, out.data(), out.size());
    lua_pushinteger(L, n);
    return 2;
}

} // namespace

// @impl 0f87-6b38-eb2c-e690
void addPatterns(lua_State *L)
{
    static const luaL_Reg ours[] = {{"find", find},
                                    {"match", match},
                                    {"gmatch", gmatch},
                                    {"gsub", gsub},
                                    {nullptr, nullptr}};
    lua_getglobal(L, "string");
    luaL_setfuncs(L, ours, 0);
    lua_pop(L, 1);
}

} // namespace dp
