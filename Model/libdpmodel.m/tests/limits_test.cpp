// Tests that nothing given to the core stops it: input nested without
// end, scripts that do not end, and files written where they may not be.
#include <atf-c++.hpp>

#include <dp/DrawingFile.h>
#include <dp/Error.h>
#include <dp/Registry.h>
#include <dp/RpcServer.h>
#include <dp/Script.h>
#include <dp/Session.h>
#include <dp/Symbol.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace dp;
using nlohmann::json;
namespace fs = std::filesystem;

namespace {

struct Bench {
    Registry registry;
    std::unique_ptr<Session> session;

    Bench()
    {
        registerCoreCommands(registry);
        session = std::make_unique<Session>(registry);
    }
    std::string code(const std::string &command, const json &params,
                     ClientId client = kLocalClient)
    {
        try {
            session->execute(command, params, client);
        } catch (const Error &e) {
            return e.code();
        }
        return "none";
    }
    /// What a script returns, or the code of its error.
    json run(const std::string &lua, const char *command = "script.run")
    {
        try {
            return session->execute(command, {{"code", lua}})["result"];
        } catch (const Error &e) {
            return e.code() + ": " + e.what();
        }
    }
};

std::string repeated(const std::string &s, int n)
{
    std::string all;
    for (int i = 0; i < n; ++i)
        all += s;
    return all;
}

void put(const std::string &path, const std::string &text)
{
    std::ofstream(path, std::ios::binary) << text;
}

std::string contentOf(const std::string &path)
{
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

} // namespace

ATF_TEST_CASE_WITHOUT_HEAD(deep_input);
ATF_TEST_CASE_BODY(deep_input)
{
    Bench b;
    RpcServer server(*b.session);
    const int n = 200000;
    const std::string list = repeated("[", n) + repeated("]", n);
    const std::string object =
        repeated("{\"a\":", n) + "1" + repeated("}", n);
    for (const std::string &deep : {list, object, repeated("[", n)}) {
        const json bare = json::parse(server.handle(deep));
        ATF_REQUIRE_EQ(bare["error"]["code"], -32700);
        const json inside = json::parse(server.handle(
            R"({"jsonrpc":"2.0","id":1,"method":"document.info","params":)" +
            deep + "}"));
        ATF_REQUIRE_EQ(inside["error"]["code"], -32700);
        put("deep.json", deep);
        ATF_REQUIRE_EQ(b.code("document.open", {{"path", "deep.json"}}),
                       "bad-file");
    }
    // Brackets in a text are no depth, nor are many lists side by side.
    json wide = json::array();
    for (int i = 0; i < 1000; ++i)
        wide.push_back(json::array({"[[[\"{{{\\"}));
    const json fine = json::parse(server.handle(
        json{{"id", 2}, {"method", "ping"}, {"params", {{"a", wide}}}}
            .dump()));
    ATF_REQUIRE(fine.contains("result"));

    const std::string svg = "<svg viewBox='0 0 9 9'>";
    const std::string line = "<path d='M0 0L9 9' stroke='black'/>";
    for (int depth : {20, n}) {
        std::string code = "none";
        try {
            parseSymbol(svg + repeated("<g>", depth) + line +
                        repeated("</g>", depth) + "</svg>");
        } catch (const Error &e) {
            code = e.code();
        }
        ATF_REQUIRE_EQ(code, depth == 20 ? "none" : "bad-svg");
    }
}

// A message with a byte that is not UTF-8, which the error quotes, gets its
// answer like another.
ATF_TEST_CASE_WITHOUT_HEAD(odd_bytes);
ATF_TEST_CASE_BODY(odd_bytes)
{
    Bench b;
    RpcServer server(*b.session);
    for (const char *line :
         {"{\"id\":1,\"m\xADthod\":\"document.info\"}", "\xFF",
          "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"no\xC3such\"}"}) {
        const json answer = json::parse(server.handle(line));
        ATF_REQUIRE_EQ(answer["error"]["code"], -32700);
    }
}

// Whatever a script does, it ends: nothing in it outlives its limits.
ATF_TEST_CASE(endless_scripts);
ATF_TEST_CASE_HEAD(endless_scripts) { set_md_var("timeout", "250"); }
ATF_TEST_CASE_BODY(endless_scripts)
{
    Bench b;
    const std::vector<const char *> endless = {
        "while true do end",
        "while true do pcall(function() while true do end end) end",
        "while true do pcall(pcall, error) end",
        "while true do pcall(dp.document.info) end",
        "xpcall(function() while true do end end,"
        " function() while true do end end)",
        "xpcall(error, function() while true do end end)",
        "local c = coroutine.wrap(function() while true do"
        " pcall(function() while true do end end) end end)"
        " while true do pcall(c) end",
        "while true do local c = coroutine.create(function()"
        " while true do end end) coroutine.resume(c) end",
        "local c = coroutine.create(function()"
        " local x <close> = setmetatable({}, {__close = function()"
        " while true do end end}) while true do end end)"
        " coroutine.resume(c) coroutine.close(c)",
        "coroutine.wrap(function()"
        " local x <close> = setmetatable({}, {__close = function()"
        " while true do end end}) while true do end end)()",
        "error(setmetatable({}, {__index = function()"
        " while true do end end}))",
        // Inside one call of the library.
        "local s = string.rep('a', 200)"
        " return s:find(string.rep('a*', 30) .. 'b')",
        "return string.rep('a', 1e6):find('.-.-.-b')",
        "return string.rep('a', 3e5):gsub('a*b', '')",
        "for _ in string.rep('a', 1e6):gmatch('.-.-b') do end",
        "local s = string.rep('a', 1e7)"
        " return s:find(string.rep('a', 5e6) .. 'b', 1, true)",
        "while true do string.rep('', 1e18) end",
        "while true do pcall(table.move, {}, 1, 1e18, 2) end",
        "local t = setmetatable({}, {__len = function() return 1e18 end})"
        " while true do pcall(table.insert, t, 1, 1) end",
        "local t = {} for i = 0, 61 do t[1 << i] = 1 end"
        " while true do pcall(table.remove, t, 1) end",
        "local s = string.rep('a', 1e8) while true do s:lower() end",
        "local s = string.rep('a', 1e8) while true do utf8.len(s) end",
        "while true do pcall(string.rep, 'a', 1e9) end",
    };
    for (const char *lua : endless) {
        const auto from = std::chrono::steady_clock::now();
        const json got = ScriptEngine(
            *b.session, {200'000'000, 256u << 20, 1, 1})
            .run("return 1")["result"];
        ATF_REQUIRE_EQ(got, 1);
        std::string code = "none";
        try {
            ScriptEngine(*b.session, {200'000'000, 256u << 20, 1, 1})
                .run(lua);
        } catch (const Error &e) {
            code = e.code();
        }
        const std::chrono::duration<double> took =
            std::chrono::steady_clock::now() - from;
        if (took.count() > 8)
            ATF_FAIL(std::to_string(took.count()) + " s for " + lua);
        ATF_REQUIRE_MATCH("script-limit|script-error|none", code);
        if (std::string(lua).starts_with("while true"))
            ATF_REQUIRE_EQ(code, "script-limit");
    }
    // A finalizer runs where no limit does.
    ATF_REQUIRE_MATCH("script-error.*__gc",
                      b.run("setmetatable({}, {__gc = print})")
                          .get<std::string>());
    // A value that is small in Lua and endless once written out.
    ATF_REQUIRE_MATCH("bad-value",
                      b.run("local t = {1} for i = 1, 90 do t = {t, t} end"
                            " return t").get<std::string>());
    // Memory that ran out can be given back, and the script goes on.
    ATF_REQUIRE_EQ(b.run("local ok = pcall(string.rep, 'a', 1e9)"
                         " return ok"), false);
}

// The text patterns are ours: they do what Lua's do.
ATF_TEST_CASE_WITHOUT_HEAD(text_patterns);
ATF_TEST_CASE_BODY(text_patterns)
{
    Bench b;
    const std::vector<std::pair<const char *, json>> cases = {
        {"('hello'):find('l')", {3, 3}},
        {"('hello'):find('l+', -2)", {4, 4}},
        {"('hello'):find('xyz')", nullptr},
        {"('hello'):find('', 10)", nullptr},
        {"('hello'):find('', 6)", {6, 5}},
        {"('a.b'):find('.', 2, true)", {2, 2}},
        {"('a+b'):find('+b', 1, true)", {2, 3}},
        {"('key = val'):match('^(%w+)%s*=%s*(%w+)$')", {"key", "val"}},
        {"('key = val'):find('(%w+) = ()')", {1, 6, "key", 7}},
        {"('  x '):match('^%s*(.-)%s*$')", "x"},
        {"('f(a(b)c)d'):match('%b()')", "(a(b)c)"},
        {"('THE (quick) fox'):find('%f[%a]%a+%f[%A]')", {1, 3}},
        {"('say \"hi\"'):match('([\"\\'])(.-)%1')", {"\"", "hi"}},
        {"('a-b]c'):match('[]-]+')", "-"},
        {"('x^y'):match('[%^]y?')", "^y"},
        {"('0x1F'):match('^0[xX](%x+)$')", "1F"},
        {"('abc'):match('[^a-b]')", "c"},
        {"('aXb'):match('%u%l')", "Xb"},
        {"('abc'):gsub('%w', '%0%0')", {"aabbcc", 3}},
        {"('abc'):gsub('', '-')", {"-a-b-c-", 4}},
        {"('hello world'):gsub('o', {o = 0})", {"hell0 w0rld", 2}},
        {"('hello'):gsub('l', function() end)", {"hello", 2}},
        {"('abc'):gsub('(a)(b)', '%2%1')", {"bac", 1}},
        {"('aaa'):gsub('a', 'b', 2)", {"bba", 2}},
        {"('aaa'):gsub('^a', 'b')", {"baa", 1}},
        {"('5%'):gsub('%%', '%%%%')", {"5%%", 1}},
        {"pcall(string.find, 'a', '[a')",
         {false, "malformed pattern (missing ']')"}},
        {"pcall(string.find, 'a', '%')",
         {false, "malformed pattern (ends with '%')"}},
        {"pcall(string.find, 'a', '(a')", {false, "unfinished capture"}},
        {"pcall(string.find, 'a', 'a*)')",
         {false, "invalid pattern capture"}},
        {"pcall(string.gsub, 'a', 'a', '%2')",
         {false, "invalid capture index %2"}},
    };
    for (const auto &[lua, expect] : cases) {
        const json got = b.run(std::string("return ") + lua);
        if (got != expect)
            ATF_FAIL(std::string(lua) + " gives " + got.dump());
    }
    ATF_REQUIRE_EQ(b.run("local t = {} for k, v in"
                         " ('a=1, b=2'):gmatch('(%w)=(%w)') do"
                         " t[#t + 1] = k .. v end"
                         " return table.concat(t, ';')"), "a1;b2");
    ATF_REQUIRE_EQ(b.run("local n = 0 for w in ('abc'):gmatch('') do"
                         " n = n + 1 end return n"), 4);
    ATF_REQUIRE(b.run("return xpcall(error, function(e) return e .. '!' end,"
                      " 'no')") == json({false, "no!"}));
    ATF_REQUIRE(b.run("local f = coroutine.wrap(function(a) local b ="
                      " coroutine.yield(a + 1) return b * 2 end)"
                      " return f(1), f(5)") == json({2, 10}));
    ATF_REQUIRE(b.run("local t = {3, 1, 2} table.sort(t)"
                      " table.insert(t, 4) table.remove(t, 1)"
                      " return table.unpack(t)") == json({2, 3, 4}));
}

// A command that writes a file is no reading one, asks for force to
// replace a file, and leaves it to the client that has the lease.
ATF_TEST_CASE_WITHOUT_HEAD(written_files);
ATF_TEST_CASE_BODY(written_files)
{
    Bench b;
    Session &s = *b.session;
    put("note.txt", "mine");
    const json note = {{"path", "note.txt"}};
    ATF_REQUIRE_EQ(b.code("document.save", note), "file-exists");
    ATF_REQUIRE_EQ(contentOf("note.txt"), "mine");
    ATF_REQUIRE(!s.file());
    const std::string save = "dp.document.save{path = 'new.json'}";
    ATF_REQUIRE_EQ(b.code("script.query", {{"code", save}}),
                   "read-only-script");
    ATF_REQUIRE_EQ(b.code("script.query",
                          {{"code", "dp.tab.activate{tab = 'Default'}"}}),
                   "read-only-script");
    ATF_REQUIRE(!fs::exists("new.json"));
    ATF_REQUIRE_EQ(b.code("script.run", {{"code", save}}), "none");
    ATF_REQUIRE(fs::exists("new.json"));
    // Its own file is saved without more; another is with force.
    ATF_REQUIRE_EQ(b.code("document.save", {{"path", "new.json"}}), "none");
    ATF_REQUIRE_EQ(b.code("document.save", {{"path", "note.txt"},
                                            {"force", true}}), "none");
    ATF_REQUIRE(contentOf("note.txt") != "mine");
    put("note.txt", "changed by another program");
    ATF_REQUIRE_EQ(b.code("document.save", note), "file-changed");
    ATF_REQUIRE_EQ(contentOf("note.txt"), "changed by another program");

    // While one client has the lease no other writes, the user excepted.
    s.releaseLease();
    const ClientId one = s.connect(), two = s.connect();
    ATF_REQUIRE_EQ(b.code("lease.request", json::object(), one), "none");
    ATF_REQUIRE_EQ(b.code("document.save", {{"path", "two.json"}}, two),
                   "no-lease");
    ATF_REQUIRE(!fs::exists("two.json"));
    ATF_REQUIRE_EQ(b.code("document.save", {{"path", "one.json"}}, one),
                   "none");
    ATF_REQUIRE_EQ(b.code("document.save", {{"path", "user.json"}}), "none");
    // With the lease free, saving does not take it.
    ATF_REQUIRE_EQ(b.code("lease.release", nullptr, one), "none");
    ATF_REQUIRE_EQ(b.code("document.save", {{"path", "two.json"}}, two),
                   "none");
    ATF_REQUIRE(!s.lease());
}

ATF_INIT_TEST_CASES(tcs)
{
    ATF_ADD_TEST_CASE(tcs, deep_input);
    ATF_ADD_TEST_CASE(tcs, odd_bytes);
    ATF_ADD_TEST_CASE(tcs, endless_scripts);
    ATF_ADD_TEST_CASE(tcs, text_patterns);
    ATF_ADD_TEST_CASE(tcs, written_files);
}
