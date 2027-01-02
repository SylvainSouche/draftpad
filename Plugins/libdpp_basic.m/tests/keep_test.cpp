// Tests that a drawing is never lost: by a file that does not open, a save
// that fails, a value that no file can hold, or a branch's commit.
#include <atf-c++.hpp>

#include "fixture.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <string>

#ifndef _WIN32
#include <sys/resource.h>

#include <csignal>
#endif

namespace fs = std::filesystem;

namespace {

std::string contentOf(const std::string &path)
{
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

void put(const std::string &path, const std::string &text)
{
    std::ofstream(path, std::ios::binary) << text;
}

/// A line L from A to B, saved in a file.
void drawAndSave(Fixture &fx, const std::string &path)
{
    fx.create({{"type", "point"}, {"name", "A"}, {"params", {0, 0}}});
    fx.create({{"type", "point"}, {"name", "B"}, {"params", {10, 0}}});
    fx.create({{"type", "line"}, {"name", "L"}, {"refs", {"A", "B"}}});
    fx.run("document.save", {{"path", path}});
}

int entriesHere()
{
    return int(std::distance(fs::directory_iterator("."),
                             fs::directory_iterator()));
}

} // namespace

// Whatever is wrong with a file, the drawing that is open stays, with its
// history and its file, and is saved as it was.
ATF_TEST_CASE_WITHOUT_HEAD(failed_open);
ATF_TEST_CASE_BODY(failed_open)
{
    Fixture fx;
    drawAndSave(fx, "good.json");
    const std::string good = contentOf("good.json");
    auto changed = [&good](auto change) {
        json j = json::parse(good);
        change(j);
        return j.dump();
    };
    const std::vector<std::string> bad = {
        "", "no JSON", "3", "[]", "{}", R"({"format": 1})",
        good.substr(0, good.size() / 2),
        changed([](json &j) { j["schema_version"] = "one"; }),
        changed([](json &j) { j["schema_version"] = 1000; }),
        changed([](json &j) { j["unit"] = "parsec"; }),
        changed([](json &j) { j["tabs"] = json::array(); }),
        changed([](json &j) { j["tabs"] = 3; }),
        changed([](json &j) { j["features"] = 3; }),
        changed([](json &j) { j["features"][0]["params"][0] = nullptr; }),
        changed([](json &j) { j["features"][1].erase("type"); }),
        changed([](json &j) { j["features"].erase(0); }),
        changed([](json &j) { j["symbols"] = {{"a/b/c", "<svg"}}; }),
    };
    for (const std::string &text : bad) {
        put("bad.json", text);
        const std::string code =
            errorCode(fx, "document.open", {{"path", "bad.json"}});
        if (code != "bad-file" && code != "unsupported-schema")
            ATF_FAIL(code + " for " + text.substr(0, 200));
        ATF_REQUIRE_EQ(fx.run("feature.list").size(), 3u);
    }
    ATF_REQUIRE_EQ(errorCode(fx, "document.open", {{"path", "none.json"}}),
                   "io-error");
    ATF_REQUIRE_EQ(fx.run("document.info")["path"], "good.json");
    fx.run("document.save");
    ATF_REQUIRE(contentOf("good.json") == good);
    fx.run("edit.undo");
    ATF_REQUIRE_EQ(fx.run("feature.list").size(), 2u);
}

#ifndef _WIN32
// A save that the disk cuts short leaves the file as it was, and nothing
// beside it; a new file is not left empty.
ATF_TEST_CASE_WITHOUT_HEAD(failed_save);
ATF_TEST_CASE_BODY(failed_save)
{
    Fixture fx;
    drawAndSave(fx, "d.json");
    const std::string good = contentOf("d.json");
    fx.create({{"type", "point"}, {"name", "C"}});
    std::signal(SIGXFSZ, SIG_IGN);
    rlimit was{};
    getrlimit(RLIMIT_FSIZE, &was);
    rlimit low = was;
    low.rlim_cur = 500;
    setrlimit(RLIMIT_FSIZE, &low);
    const std::string own = errorCode(fx, "document.save", json::object());
    const std::string other =
        errorCode(fx, "document.save", {{"path", "new.json"}});
    setrlimit(RLIMIT_FSIZE, &was);
    ATF_REQUIRE_EQ(own, "io-error");
    ATF_REQUIRE_EQ(other, "io-error");
    ATF_REQUIRE(contentOf("d.json") == good);
    ATF_REQUIRE(!fs::exists("new.json"));
    ATF_REQUIRE_EQ(entriesHere(), 1);
    fx.run("document.save"); // with room again
    Fixture reader;
    ATF_REQUIRE_EQ(reader.run("document.open", {{"path", "d.json"},
                                                {"readOnly", true}})
                       ["features"], 4);
}

// A save keeps what the file is: its permissions, and the links to it. It
// keeps others out too.
ATF_TEST_CASE_WITHOUT_HEAD(saved_in_place);
ATF_TEST_CASE_BODY(saved_in_place)
{
    Fixture fx, other;
    fs::create_directory("sub");
    drawAndSave(fx, "sub/d.json");
    const auto mode = fs::perms::owner_read | fs::perms::owner_write |
                      fs::perms::group_read;
    fs::permissions("sub/d.json", mode);
    fx.run("document.save", {{"force", true}});
    ATF_REQUIRE(fs::status("sub/d.json").permissions() == mode);
    ATF_REQUIRE_EQ(errorCode(other, "document.open",
                             {{"path", "sub/d.json"}}), "file-in-use");
    fs::create_symlink("sub/d.json", "link.json");
    fx.run("document.close");
    fx.run("document.open", {{"path", "link.json"}});
    fx.create({{"type", "point"}});
    fx.run("document.save");
    ATF_REQUIRE(fs::is_symlink("link.json"));
    ATF_REQUIRE(contentOf("sub/d.json") == contentOf("link.json"));
    ATF_REQUIRE_EQ(json::parse(contentOf("sub/d.json"))["features"].size(),
                   4u);
    fx.run("document.close");
    fs::create_hard_link("sub/d.json", "hard.json");
    fx.run("document.open", {{"path", "hard.json"}});
    fx.create({{"type", "point"}});
    fx.run("document.save");
    ATF_REQUIRE(contentOf("sub/d.json") == contentOf("hard.json"));
    // Where no other file can be made, the file itself is written.
    fx.run("document.close");
    fx.run("document.open", {{"path", "sub/d.json"}});
    fx.create({{"type", "point"}});
    fs::permissions("sub", fs::perms::owner_read | fs::perms::owner_exec);
    const std::string code = errorCode(fx, "document.save", json::object());
    fs::permissions("sub", fs::perms::owner_all);
    ATF_REQUIRE_EQ(code, "none");
    ATF_REQUIRE_EQ(json::parse(contentOf("sub/d.json"))["features"].size(),
                   6u);
}
#endif

// Save As onto the drawing's own file saves it; opening it again reads it
// again, and leaves it alone when it is no drawing any more.
ATF_TEST_CASE_WITHOUT_HEAD(own_file);
ATF_TEST_CASE_BODY(own_file)
{
    Fixture fx, other;
    drawAndSave(fx, "d.json");
    fx.create({{"type", "point"}, {"name", "C"}});
    fx.run("document.save", {{"path", "./d.json"}});
    ATF_REQUIRE_EQ(json::parse(contentOf("d.json"))["features"].size(), 4u);
    fx.create({{"type", "point"}, {"name", "D"}});
    ATF_REQUIRE_EQ(fx.run("document.open", {{"path", "d.json"}})["features"],
                   4);
    ATF_REQUIRE_EQ(errorCode(other, "document.open", {{"path", "d.json"}}),
                   "file-in-use");
    fx.run("document.save"); // as read: no change on disk to report
    const std::string good = contentOf("d.json");
    put("d.json", "spoiled by another program");
    ATF_REQUIRE_EQ(errorCode(fx, "document.open", {{"path", "d.json"}}),
                   "bad-file");
    ATF_REQUIRE_EQ(fx.run("feature.list").size(), 4u);
    ATF_REQUIRE_EQ(errorCode(fx, "document.save", json::object()),
                   "file-changed");
    fx.run("document.save", {{"force", true}});
    ATF_REQUIRE(contentOf("d.json") == good);
    fs::remove("d.json");
    fx.run("document.save", {{"force", true}});
    ATF_REQUIRE(contentOf("d.json") == good);
}

// Whoever reads the file, an instance or another program, keeps no one from
// saving it, and it has no other copy afterwards.
ATF_TEST_CASE_WITHOUT_HEAD(saved_while_read);
ATF_TEST_CASE_BODY(saved_while_read)
{
    Fixture fx, reader, other;
    drawAndSave(fx, "d.json");
    reader.run("document.open", {{"path", "d.json"}, {"readOnly", true}});
    fx.create({{"type", "point"}});
    fx.run("document.save");
    ATF_REQUIRE_EQ(json::parse(contentOf("d.json"))["features"].size(), 4u);
    {
        std::ifstream program("d.json");
        ATF_REQUIRE(program.good());
        fx.create({{"type", "point"}});
        fx.run("document.save");
    }
    ATF_REQUIRE_EQ(json::parse(contentOf("d.json"))["features"].size(), 5u);
    ATF_REQUIRE_EQ(errorCode(other, "document.open", {{"path", "d.json"}}),
                   "file-in-use");
    reader.run("document.close");
    ATF_REQUIRE_EQ(entriesHere(), 1);
    fs::create_hard_link("d.json", "hard.json");
    fx.create({{"type", "point"}});
    fx.run("document.save");
    ATF_REQUIRE(contentOf("hard.json") == contentOf("d.json"));
}

// What no file can hold is refused where it is given.
ATF_TEST_CASE_WITHOUT_HEAD(values_kept);
ATF_TEST_CASE_BODY(values_kept)
{
    Fixture fx;
    drawAndSave(fx, "d.json");
    const double inf = std::numeric_limits<double>::infinity();
    const double nan = std::numeric_limits<double>::quiet_NaN();
    for (const json &x : {json(inf), json(-inf), json(nan), json("1e999"),
                          json("1e308 km")}) {
        ATF_REQUIRE_EQ(errorCode(fx, "feature.create",
                               {{"type", "point"}, {"params", {x, 1}}}),
                     "bad-value");
        ATF_REQUIRE_EQ(errorCode(fx, "feature.set",
                               {{"id", "A"}, {"params", {{"x", x}}}}),
                     "bad-value");
        ATF_REQUIRE_EQ(errorCode(fx, "feature.create",
                               {{"type", "line"}, {"refs", {{x, 1}, "A"}}}),
                     "bad-value");
    }
    for (const char *code :
         {"dp.feature.create{type = 'point', params = {0/0, 1}}",
          "dp.feature.create{type = 'point', params = {1, math.huge}}"})
        ATF_REQUIRE_EQ(errorCode(fx, "script.run", {{"code", code}}),
                       "bad-value");
    for (const std::string bad :
         {"\xff", "a\xc3", "\xc0\xaf", "\xed\xa0\x80", "\xf4\x90\x80\x80"}) {
        ATF_REQUIRE_EQ(errorCode(fx, "feature.create",
                               {{"type", "point"}, {"name", bad}}),
                     "bad-value");
        ATF_REQUIRE_EQ(errorCode(fx, "attribute.set",
                               {{"id", "A"}, {"name", bad},
                                {"type", "text"}, {"value", "v"}}),
                     "bad-value");
    }
    fx.create({{"type", "point"}, {"name", "\xc3\xa9t\xc3\xa9 \xf0\x9f\x98"
                                           "\x80"}});
    fx.run("document.save");
    fx.run("document.open", {{"path", "d.json"}});
    ATF_REQUIRE_EQ(fx.run("feature.list").size(), 4u);
}

// A symbol first used on a branch goes to the drawing with its commit.
ATF_TEST_CASE_WITHOUT_HEAD(branch_symbols);
ATF_TEST_CASE_BODY(branch_symbols)
{
    Fixture fx;
    drawAndSave(fx, "d.json");
    Session &s = *fx.session;
    s.releaseLease();
    fx.run("lease.request", {{"class", "servant"}});
    const json key = fx.run("symbol.list")[0]["key"];
    fx.run("feature.style",
           {{"ids", {"A"}}, {"style", {{"point", "svg"}, {"marker", key}}}});
    fx.run("lease.commit");
    fx.run("document.save");
    Fixture other;
    ATF_REQUIRE_EQ(other.run("document.open", {{"path", "d.json"},
                                               {"readOnly", true}})
                       ["features"], 3);
    ATF_REQUIRE(other.session->document().symbols().count(key) == 1);
}

ATF_INIT_TEST_CASES(tcs)
{
    ATF_ADD_TEST_CASE(tcs, failed_open);
#ifndef _WIN32
    ATF_ADD_TEST_CASE(tcs, failed_save);
    ATF_ADD_TEST_CASE(tcs, saved_in_place);
#endif
    ATF_ADD_TEST_CASE(tcs, own_file);
    ATF_ADD_TEST_CASE(tcs, saved_while_read);
    ATF_ADD_TEST_CASE(tcs, values_kept);
    ATF_ADD_TEST_CASE(tcs, branch_symbols);
}
