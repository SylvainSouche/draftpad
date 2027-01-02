// Tests of the command API at its edges: what it says of wrong arguments,
// and that what a macro records reads back the same.
#include <atf-c++.hpp>

#include "fixture.h"

#include <cmath>
#include <iostream>
#include <map>
#include <string>
#include <vector>

namespace {

/// Two crossing lines A and B, a third, C, parallel to A, and a circle K.
void drawLines(Fixture &fx)
{
    fx.create({{"type", "line"}, {"name", "A"}, {"refs", {{0, 0}, {10, 0}}}});
    fx.create({{"type", "line"},
               {"name", "B"},
               {"refs", {{4, -5}, {4, 5}}}});
    fx.create({{"type", "line"}, {"name", "C"}, {"refs", {{0, 3}, {10, 3}}}});
    fx.create({{"type", "circle"},
               {"name", "K"},
               {"refs", {{20, 0}}},
               {"params", {5}}});
}

/// A command given wrong arguments, and the code of its refusal.
struct Wrong {
    const char *command;
    json params;
    const char *code;
};

} // namespace

ATF_TEST_CASE_WITHOUT_HEAD(wrong_arguments);
ATF_TEST_CASE_BODY(wrong_arguments)
{
    Fixture fx;
    drawLines(fx);
    const json on = {{"on", "K"}, {"at", {20, 9}}};
    const std::vector<Wrong> wrong = {
        {"feature.get", {{"id", 12}}, "bad-params"},
        {"feature.get", {{"id", "Nobody"}}, "unknown-feature"},
        {"feature.create", {{"type", "spline"}}, "unknown-type"},
        {"feature.create",
         {{"type", "parallel"}, {"refs", {"A", "K"}}}, "bad-feature"},
        {"feature.create",
         {{"type", "line"}, {"refs", {{0, 0}, {{"on", 3}}}}}, "bad-ref"},
        {"feature.create", {{"type", "text"}}, "bad-feature"},
        {"feature.create",
         {{"type", "point"}, {"layer", "Attic"}}, "unknown-layer"},
        {"feature.set", {{"id", "A"}, {"colour", "red"}}, "bad-params"},
        {"vertex.eval", {{"call", "intersect"}, {"args", {"A"}}},
         "bad-params"},
        {"vertex.eval", {{"call", "intersect"}, {"args", {"A", "C"}}},
         "no-intersection"},
        {"vertex.eval", {{"call", "end"}, {"args", {"A", "B"}}},
         "bad-params"},
        {"vertex.eval", {{"call", "corner"}, {"args", {"A"}}},
         "unknown-vertex"},
        {"tab.activate", {{"tab", "Attic"}}, "unknown-tab"},
        {"layer.setCurrent", {{"layer", "Attic"}}, "unknown-layer"},
    };
    const std::uint64_t version = fx.session->version();
    bool right = true;
    for (const Wrong &w : wrong)
        if (const std::string code = errorCode(fx, w.command, w.params);
            code != w.code) {
            std::cerr << w.command << " " << w.params << ": " << code
                      << ", not " << w.code << "\n";
            right = false;
        }
    ATF_REQUIRE(right);
    ATF_REQUIRE_EQ(fx.session->version(), version); // nothing changed
}

// A property that does not hold what its type says is refused, made or
// changed, before anything reads it; one that no type knows is kept.
ATF_TEST_CASE_WITHOUT_HEAD(properties_checked);
ATF_TEST_CASE_BODY(properties_checked)
{
    Fixture fx;
    drawLines(fx);
    const std::map<std::string, json> wrong = {
        {"boolean", 1}, {"number", "wide"}, {"string", false},
        {"[x, y]", {1, "y"}}};
    const json types = fx.run("types.list");
    int checked = 0;
    for (const json &type : types)
        for (const json &p : type["props"]) {
            ATF_REQUIRE(!p["description"].get<std::string>().empty());
            const std::string name = p["name"];
            for (const json &value : {wrong.at(p["kind"]), json()}) {
                ATF_REQUIRE_EQ(errorCode(fx, "feature.create",
                                         {{"type", type["name"]},
                                          {"props", {{name, value}}}}) ==
                                   "none",
                               false);
                ++checked;
            }
        }
    ATF_REQUIRE(checked > 40);
    ATF_REQUIRE_EQ(errorCode(fx, "feature.set",
                             {{"id", "A"}, {"props", {{"infinite", 1}}}}),
                   "bad-feature");
    fx.run("feature.set", {{"id", "A"}, {"props", {{"mine", {1, "a"}}}}});
    const json kept = fx.run("feature.get", {{"id", "A"}})["props"]["mine"];
    ATF_REQUIRE_EQ(kept, json({1, "a"}));
}

ATF_TEST_CASE_WITHOUT_HEAD(places_evaluated);
ATF_TEST_CASE_BODY(places_evaluated)
{
    Fixture fx;
    drawLines(fx);
    json at = fx.run("vertex.eval",
                     {{"call", "intersect"}, {"args", {"A", "B"}}});
    ATF_REQUIRE(near(at["x"], 4) && near(at["y"], 0));
    at = fx.run("vertex.eval", {{"call", "center"}, {"args", {"K"}}});
    ATF_REQUIRE(near(at["x"], 20) && near(at["y"], 0));
    // A point put on a circle goes to its nearest place there.
    fx.create({{"type", "line"},
               {"name", "D"},
               {"refs", {{{"on", "K"}, {"at", {20, 9}}}, {20, 12}}}});
    const json d = fx.run("feature.get", {{"id", "D"}});
    ATF_REQUIRE(near(d["vertices"]["start"][0], 20));
    ATF_REQUIRE(near(d["vertices"]["start"][1], 5));
}

// A feature of any type, made without what it is on, is made or refused.
ATF_TEST_CASE_WITHOUT_HEAD(made_on_nothing);
ATF_TEST_CASE_BODY(made_on_nothing)
{
    Fixture fx;
    for (const json &type : fx.run("types.list"))
        for (const json &refs : {json::array(), json::array({{{"frame",
                                                               "origin"}}})})
            errorCode(fx, "feature.create",
                      {{"type", type["name"]}, {"refs", refs}});
    for (const char *dimension : {"angle", "distance", "dx", "dy", "length"})
        ATF_REQUIRE_EQ(
            errorCode(fx, "feature.create", {{"type", dimension}}),
            "bad-feature");
}

// Whatever a name holds, a macro says it back, and runs nothing of it.
ATF_TEST_CASE_WITHOUT_HEAD(macro_quotes);
ATF_TEST_CASE_BODY(macro_quotes)
{
    const std::string name = "a\"b\\c\nd\re\tf\x01" "7\") dp.edit.undo() --";
    Fixture fx;
    fx.run("macro.start");
    fx.create({{"type", "text"},
               {"props",
                {{"text", name}, {"position", {1, 2}}, {"no ident", 3}}}});
    const std::string macro = fx.run("macro.stop")["script"];
    Fixture other;
    other.run("script.run", {{"code", macro}});
    const auto texts = [](Fixture &f) {
        json found = json::array();
        const json list = f.run("feature.list", {{"type", "text"}});
        for (const json &t : list)
            found.push_back(f.run("feature.get", {{"id", t["id"]}})["props"]);
        return found;
    };
    ATF_REQUIRE_EQ(texts(fx).size(), 1u);
    ATF_REQUIRE_EQ(texts(fx)[0]["text"], name);
    ATF_REQUIRE_EQ(texts(other), texts(fx));
}

ATF_TEST_CASE_WITHOUT_HEAD(script_values);
ATF_TEST_CASE_BODY(script_values)
{
    Fixture fx;
    auto result = [&](const char *code) {
        return fx.run("script.run", {{"code", code}})["result"];
    };
    ATF_REQUIRE_EQ(result("return {a = {1, 2.5}, b = 'x', c = true}"),
                   json({{"a", {1, 2.5}}, {"b", "x"}, {"c", true}}));
    ATF_REQUIRE_EQ(result("return dp.array{}"), json::array());
    ATF_REQUIRE_EQ(result("return {n = dp.null}"), json({{"n", nullptr}}));
    // Deeper than the stack Lua gives a function without being asked.
    json nested = 7;
    for (int i = 0; i < 90; ++i)
        nested = json({{"t", nested}});
    ATF_REQUIRE_EQ(result("local t = 7\n"
                          "for i = 1, 90 do t = {t = t} end\nreturn t"),
                   nested);
    // The error of a command, as a script catches it.
    ATF_REQUIRE_EQ(result("local ok, e = pcall(dp.feature.get, {id = 'No'})\n"
                          "return {ok, e.code}"),
                   json({false, "unknown-feature"}));
    // What is not data is refused, and so is what has no end.
    for (const char *code :
         {"return print", "return {1, x = 2}",
          "local t = {}; t.t = t; return t",
          "return dp.feature.get({id = print})", "dp.call(12)"})
        ATF_REQUIRE(errorCode(fx, "script.run", {{"code", code}}) != "none");
}

// solve = false leaves the solving to the end of a script, or to the
// command of it that solves; outside a script, nothing changes.
ATF_TEST_CASE_WITHOUT_HEAD(script_solves_once);
ATF_TEST_CASE_BODY(script_solves_once)
{
    const std::string make =
        "local function make(t) t.solve = false\n"
        "  return dp.feature.create(t) end\n"
        "local p = make{type = 'point', name = 'P', params = {3, 4}}\n"
        "make{type = 'coincident', refs = {p.id, {frame = 'origin'}}}\n";
    const std::string place =
        "return dp.feature.get{id = 'P'}.params";
    auto atOrigin = [](const json &p) {
        return std::abs(p[0].get<double>()) < 1e-6 &&
               std::abs(p[1].get<double>()) < 1e-6;
    };
    auto at = [](Fixture &fx) {
        return fx.run("feature.get", {{"id", "P"}})["params"];
    };
    {
        Fixture fx;
        ATF_REQUIRE_EQ(
            fx.run("script.run", {{"code", make + place}})["result"],
            json({3, 4}));
        ATF_REQUIRE(atOrigin(at(fx)));
    }
    {
        Fixture fx;
        const std::string code = make + "dp.solver.solve()\n" + place;
        ATF_REQUIRE(atOrigin(
            fx.run("script.run", {{"code", code}})["result"]));
        // Changed after a command that solved, and left again.
        fx.run("script.run",
               {{"code", "dp.solver.solve()\ndp.feature.set{id = 'P', "
                         "params = {5, 6}, solve = false}"}});
        ATF_REQUIRE(atOrigin(at(fx)));
    }
    Fixture fx;
    fx.run("feature.create",
           {{"type", "point"}, {"name", "P"}, {"params", {3, 4}}});
    fx.run("feature.create",
           {{"type", "coincident"},
            {"refs", {"P", {{"frame", "origin"}}}}, {"solve", false}});
    ATF_REQUIRE(atOrigin(at(fx)));
}

ATF_INIT_TEST_CASES(tcs)
{
    ATF_ADD_TEST_CASE(tcs, wrong_arguments);
    ATF_ADD_TEST_CASE(tcs, properties_checked);
    ATF_ADD_TEST_CASE(tcs, places_evaluated);
    ATF_ADD_TEST_CASE(tcs, made_on_nothing);
    ATF_ADD_TEST_CASE(tcs, macro_quotes);
    ATF_ADD_TEST_CASE(tcs, script_values);
    ATF_ADD_TEST_CASE(tcs, script_solves_once);
}
