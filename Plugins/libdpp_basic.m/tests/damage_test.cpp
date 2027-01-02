// Damaged files and messages, made from a fixed seed: whatever is wrong in
// them, they are refused with an error or read for what they say, and the
// drawing and the server go on.
#include <atf-c++.hpp>

#include "drawings.h"
#include "fixture.h"

#include <dp/RpcServer.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace {

using drawings::Dice;

std::string contentOf(const std::string &path)
{
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

void put(const std::string &path, const std::string &text)
{
    std::ofstream(path, std::ios::binary) << text;
}

/// A drawing with something of most kinds.
void draw(Fixture &fx)
{
    fx.create({{"type", "point"}, {"name", "A"}, {"params", {0, 0}}});
    fx.create({{"type", "point"}, {"name", "B"}, {"params", {80, 0}}});
    fx.create({{"type", "line"}, {"name", "L"}, {"refs", {"A", "B"}}});
    fx.create({{"type", "circle"}, {"name", "C"}, {"params", {40, 30, 9}}});
    fx.create({{"type", "arc"}, {"name", "K"},
               {"params", {0, 50, 10, 170, 200}}});
    fx.create({{"type", "wall"}, {"name", "W"}, {"refs", {"L"}},
               {"props", {{"width", 10}}}});
    fx.create({{"type", "opening"}, {"name", "O"}, {"refs", {"W"}},
               {"params", {30}}, {"props", {{"width", 15}}}});
    fx.create({{"type", "line"}, {"name", "M"}, {"refs", {{0, 20}, {90, 45}}}});
    fx.create({{"type", "line"}, {"name", "X"}, {"refs", {{40, 9}, {40, 60}}}});
    fx.create({{"type", "distance"}, {"name", "D"}, {"refs", {"A", "B"}},
               {"props", {{"value", 80}}}});
    fx.create({{"type", "horizontal"}, {"name", "H"}, {"refs", {"L"}}});
    fx.create({{"type", "text"}, {"name", "T"}, {"refs", {"A"}},
               {"props", {{"text", "here"}}}});
    fx.run("layer.create", {{"name", "Pipes"}});
    fx.run("tab.create", {{"name", "Other"}});
    fx.run("tab.activate", {{"tab", "Default"}});
    fx.run("attribute.set",
           {{"id", "C"}, {"name", "use"}, {"type", "text"},
            {"value", "drain"}});
}

/// A value that may be anything.
json oddValue(Dice &dice, int depth = 0)
{
    static const std::vector<json> odd = {
        nullptr, true, false, 0, -1, 1, 1e308, -1e308, 1e-308, 1e18, -1e18,
        9007199254740993, 18446744073709551615u, 0.1, "", "A", "L", "C", "D",
        "K", "T", "point", "line", "geometry", "2 in", "1e999", "nan",
        "\xC3\xA9", "\n\t\"", "a/b/c", std::string(3000, 'x'),
        json::array(), json::object(), json{{"frame", "x-axis"}},
        json{{"frame", 3}}, json{{"id", "A"}}, json{{"feature", "L"},
                                                    {"vertex", "end"}},
        json::array({0, 0}), json::array({1e200, -1e200}),
        json::array({nullptr, 1}), json::array({"A", "B"}),
        json::array({"L", "L"}), json::array({json::array()})};
    const int n = int(odd.size());
    if (depth < 3 && dice.chance(15)) {
        json a = json::array();
        for (int i = dice.below(4); i >= 0; --i)
            a.push_back(oddValue(dice, depth + 1));
        return a;
    }
    return odd[std::size_t(dice.below(n))];
}

/// Every place in a JSON value.
void placesOf(json &j, std::vector<json *> &places)
{
    places.push_back(&j);
    if (j.is_structured())
        for (json &child : j)
            placesOf(child, places);
}

/// Replaces, removes or repeats a few things in a drawing.
json damaged(json j, Dice &dice)
{
    for (int i = dice.chance(70) ? 0 : 2; i >= 0; --i) {
        std::vector<json *> places;
        placesOf(j, places);
        // dice.below goes to 32767, far more than the places here.
        json &at = *places[std::size_t(dice.below(int(places.size())))];
        if (at.is_array() && !at.empty() && dice.chance(60)) {
            const std::size_t k = std::size_t(dice.below(int(at.size())));
            if (dice.chance(50))
                at.erase(k);
            else
                at.push_back(json(at[k]));
        } else if (at.is_object() && !at.empty() && dice.chance(60)) {
            at.erase(std::next(at.begin(), dice.below(int(at.size()))));
        } else if (at.is_number() && dice.chance(40)) {
            at = at.get<double>() * dice.between(-3, 3);
        } else {
            at = oddValue(dice);
        }
    }
    return j;
}

/// Changes, drops, repeats or cuts a few bytes of a text.
std::string garbled(std::string s, Dice &dice)
{
    for (int i = dice.below(4); i >= 0 && !s.empty(); --i) {
        const std::size_t at = std::size_t(dice.below(int(s.size())));
        const std::size_t n = std::size_t(1 + dice.below(40));
        switch (dice.below(5)) {
        case 0: s[at] = char(dice.below(256)); break;
        case 1: s.erase(at, n); break;
        case 2: s.insert(at, s.substr(at, n)); break;
        case 3: s.insert(at, 1, "{}[]\",:0-e\\\x80\xFF"[dice.below(13)]); break;
        default:
            if (dice.chance(20))
                s.resize(at);
        }
    }
    return s;
}

/// Opens a file; returns the code of its error, or "none".
std::string opened(Fixture &fx, const std::string &path,
                   bool readOnly = false)
{
    try {
        fx.run("document.open", {{"path", path}, {"readOnly", readOnly}});
    } catch (const Error &e) {
        return e.code();
    } catch (const std::exception &e) {
        ATF_FAIL(path + ": not an error of ours: " + e.what());
    }
    return "none";
}

/// A parameter's value that may well be right, in the drawing above.
json likely(const std::string &name, const json &what, Dice &dice)
{
    static const std::vector<const char *> features = {
        "A", "B", "L", "C", "K", "D", "H", "T", "W", "O", "M", "X"};
    static const std::map<std::string, std::vector<json>> named = {
        {"type", {"point", "line", "circle", "arc", "distance", "angle",
                  "coincident", "parallel", "tangent", "wall", "opening",
                  "text"}},
        {"name", {"use", "Other", "New"}},
        {"tab", {"Other", "Default"}},
        {"layer", {"Pipes", "Default"}},
        {"unit", {"mm", "in"}},
        {"path", {"good.json"}},
        {"call", {"center", "start", "end", "middle", "intersection"}},
        {"wall", {"W", "L"}},
        {"cutter", {"L", "M", "X", "C"}},
        {"at", {json::array({40, 0}), json::array({40, 39}),
                json::array({{40, 0}}), json::array({{49, 30}, {31, 30}})}},
        {"keep", {json::array({10, 0}), json::array({40, 39})}},
        {"start", {json::array({0, 90}), "A"}},
        {"elements", {json::array({{{"to", {20, 90}}}, {{"to", {20, 70}}}}),
                      json::array({{{"to", {9, 9}}, {"arc", true},
                                    {"direction", {1, 0}}}})}}};
    auto feature = [&] {
        return features[std::size_t(dice.below(int(features.size())))];
    };
    const json type = what.value("type", json());
    if (what.contains("enum"))
        return what["enum"][std::size_t(
            dice.below(int(what["enum"].size())))];
    if (type == "boolean")
        return dice.chance(50);
    if (type == "number" || type == "integer" || type.is_array())
        return dice.below(3) ? dice.below(4) : dice.below(200) - 50;
    if (auto it = named.find(name); it != named.end())
        return it->second[std::size_t(dice.below(int(it->second.size())))];
    if (name == "refs" || name == "ids" || name == "args")
        return dice.chance(50) ? json::array({feature()})
                               : json::array({feature(), feature()});
    if (type == "array")
        return json::array({dice.below(99), dice.below(99)});
    return feature();
}

/// Values for a command's parameters, likely ones or anything.
json paramsFor(const json &schema, Dice &dice)
{
    json p = json::object();
    const json required = schema.value("required", json::array());
    const json properties = schema.value("properties", json::object());
    for (const auto &[name, what] : properties.items()) {
        const bool needed = std::find(required.begin(), required.end(),
                                      name) != required.end();
        if (dice.chance(needed ? 97 : 30))
            p[name] = dice.chance(25) ? oddValue(dice)
                                      : likely(name, what, dice);
    }
    return p;
}

} // namespace

// A damaged file is refused, and the drawing open before stays; or it is
// read, and is then a drawing that can be listed, saved and read again.
ATF_TEST_CASE(damaged_files);
ATF_TEST_CASE_HEAD(damaged_files) { set_md_var("timeout", "600"); }
ATF_TEST_CASE_BODY(damaged_files)
{
    std::size_t features = 0;
    {
        Fixture maker;
        draw(maker);
        maker.run("document.save", {{"path", "good.json"}});
        features = maker.run("feature.list").size();
    }
    const std::string good = contentOf("good.json");
    const json tree = json::parse(good);
    Fixture fx;
    ATF_REQUIRE_EQ(opened(fx, "good.json"), "none");
    int refused = 0, read = 0;
    for (unsigned i = 0; i < 20000; ++i) {
        Dice dice(i);
        const std::string text = i % 2 ? garbled(good, dice)
                                       : damaged(tree, dice).dump();
        put("bad.json", text);
        // The last one named is the one that stopped the test.
        std::printf("file %u\n", i);
        std::fflush(stdout);
        if (opened(fx, "bad.json") != "none") {
            ++refused;
            ATF_REQUIRE_EQ(fx.run("feature.list").size(), features);
            continue;
        }
        ++read;
        const std::size_t now = fx.run("feature.list").size();
        const std::string why = "file " + std::to_string(i);
        try {
            fx.run("document.save", {{"path", "again.json"}, {"force", true}});
        } catch (const std::exception &e) {
            ATF_FAIL(why + " is read but not saved: " + e.what());
        }
        if (const std::string code = opened(fx, "again.json"); code != "none")
            ATF_FAIL(why + " is read, saved, then refused: " + code);
        ATF_REQUIRE_EQ(fx.run("feature.list").size(), now);
        ATF_REQUIRE_EQ(opened(fx, "good.json"), "none");
    }
    std::printf("%d refused, %d read\n", refused, read);
    ATF_REQUIRE(refused > 400 && read > 400); // both are tried
}

// Any message gets one answer, a result or an error with a reason, never a
// fault of the server; and the drawing can still be saved and read.
ATF_TEST_CASE(damaged_messages);
ATF_TEST_CASE_HEAD(damaged_messages) { set_md_var("timeout", "600"); }
ATF_TEST_CASE_BODY(damaged_messages)
{
    Fixture fx;
    draw(fx);
    fx.run("document.save", {{"path", "good.json"}});
    fx.session->releaseLease(); // the client's, from here
    RpcServer server(*fx.session);
    std::vector<const Command *> commands;
    for (const Command *c : fx.registry.commands())
        // Not those that write where they are told, nor scripts, which
        // limits_test is for.
        if (c->access() != Access::Files &&
            c->name().rfind("script.", 0) != 0)
            commands.push_back(c);
    ATF_REQUIRE(commands.size() > 50);
    int results = 0, errors = 0;
    std::set<std::string> ran;
    for (unsigned i = 0; i < 50000; ++i) {
        Dice dice(i);
        const Command &c =
            *commands[std::size_t(dice.below(int(commands.size())))];
        const json params = paramsFor(c.inputSchema(), dice);
        std::string line = json{{"jsonrpc", "2.0"}, {"id", i},
                                {"method", c.name()}, {"params", params}}
                               .dump();
        const bool whole = !dice.chance(20);
        if (!whole)
            line = garbled(line, dice);
        std::printf("message %u: %s\n", i, line.substr(0, 300).c_str());
        std::fflush(stdout);
        const std::string text = server.handle(line);
        if (whole || !text.empty()) { // garbled, it may ask for no answer
            const json answer = json::parse(text, nullptr, false);
            if (!answer.is_object() ||
                answer.contains("result") == answer.contains("error"))
                ATF_FAIL("no answer to " + line + ": " + text);
            if (answer.contains("error") &&
                answer["error"]["code"] == -32603)
                ATF_FAIL("a fault, for " + line + ": " + text);
            (answer.contains("result") ? results : errors) += 1;
            if (answer.contains("result"))
                ran.insert(c.name());
        }
        if (i % 50 != 49)
            continue;
        // Out of a branch, whatever is there is a drawing.
        server.handle(R"({"jsonrpc":"2.0","id":1,"method":"lease.discard"})");
        server.handle(R"({"jsonrpc":"2.0","id":1,"method":"lease.release"})");
        const std::string why = "after message " + std::to_string(i);
        try {
            fx.run("document.save", {{"path", "now.json"}, {"force", true}});
        } catch (const std::exception &e) {
            ATF_FAIL(why + ", not saved: " + e.what());
        }
        Fixture reader;
        if (const std::string code = opened(reader, "now.json", true);
            code != "none")
            ATF_FAIL(why + ", saved, then refused: " + code);
        ATF_REQUIRE_EQ(opened(fx, "good.json"), "none");
        fx.session->releaseLease();
    }
    std::printf("%d results, %d errors, %zu of %zu commands gave a result\n",
                results, errors, ran.size(), commands.size());
    for (const Command *c : commands)
        if (!ran.count(c->name()))
            std::printf("only errors from %s\n", c->name().c_str());
    ATF_REQUIRE(results > 1000 && errors > 1000);
    ATF_REQUIRE(ran.size() * 10 > commands.size() * 8);
}

ATF_INIT_TEST_CASES(tcs)
{
    ATF_ADD_TEST_CASE(tcs, damaged_files);
    ATF_ADD_TEST_CASE(tcs, damaged_messages);
}
