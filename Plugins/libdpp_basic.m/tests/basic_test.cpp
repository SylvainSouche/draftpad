// Tests of the basic plugin through the core's commands, as a script
// or the GUI would drive them.
#include <atf-c++.hpp>

#include <dp/Error.h>
#include <dp/Registry.h>
#include <dp/Serializer.h>
#include <dp/Session.h>
#include <dp/testing/Documented.h>

#include "fixture.h"
#include "legacy_drawings.h"

#include <algorithm>
#include <clocale>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <numbers>

using namespace dp;
using nlohmann::json;

namespace {

/// A segment between two new named points.
void segment(Fixture &fx, const std::string &name, const std::string &a,
             Vec2 pa, const std::string &b, Vec2 pb)
{
    fx.create({{"type", "point"}, {"name", a}, {"params", {pa.x, pa.y}}});
    fx.create({{"type", "point"}, {"name", b}, {"params", {pb.x, pb.y}}});
    fx.create({{"type", "line"}, {"name", name}, {"refs", {a, b}}});
}

} // namespace

ATF_TEST_CASE_WITHOUT_HEAD(commands_documented);
ATF_TEST_CASE_BODY(commands_documented)
{
    Fixture fx;
    for (const Command *c : fx.registry.commands())
        ATF_REQUIRE_EQ(dp::testing::undocumented(*c), "");
}

ATF_TEST_CASE_WITHOUT_HEAD(plugin_registers);
ATF_TEST_CASE_BODY(plugin_registers)
{
    Fixture fx;
    for (const char *t : {"point", "line", "circle", "arc", "guide",
                          "text", "coincident", "horizontal", "vertical",
                          "parallel", "orthogonal", "collinear", "tangent",
                          "symmetric", "curveParameter", "angle",
                          "distance", "dx", "dy", "length", "fixed"})
        ATF_REQUIRE(fx.registry.featureType(t) != nullptr);
}

ATF_TEST_CASE_WITHOUT_HEAD(rectangle_fully_constrained);
ATF_TEST_CASE_BODY(rectangle_fully_constrained)
{
    Fixture fx;
    for (auto [n, x, y] : {std::tuple{"A", 0.1, 0.2}, {"B", 9.0, 0.5},
                           {"C", 8.5, 4.2}, {"D", -0.3, 3.9}})
        fx.create({{"type", "point"}, {"name", n}, {"params", {x, y}}});
    fx.create({{"type", "line"}, {"name", "AB"}, {"refs", {"A", "B"}}});
    fx.create({{"type", "line"}, {"name", "BC"}, {"refs", {"B", "C"}}});
    fx.create({{"type", "line"}, {"name", "CD"}, {"refs", {"C", "D"}}});
    fx.create({{"type", "line"}, {"name", "DA"}, {"refs", {"D", "A"}}});
    fx.create({{"type", "fixed"}, {"refs", {"A"}},
               {"props", {{"x", 0}, {"y", 0}}}});
    fx.create({{"type", "horizontal"}, {"refs", {"AB"}}});
    fx.create({{"type", "horizontal"}, {"refs", {"CD"}}});
    fx.create({{"type", "vertical"}, {"refs", {"BC"}}});
    fx.create({{"type", "vertical"}, {"refs", {"DA"}}});
    ATF_REQUIRE_EQ(fx.state("C"), "under");
    fx.create({{"type", "length"}, {"refs", {"AB"}},
               {"props", {{"value", "1 cm"}}}});
    json last = fx.create({{"type", "length"}, {"refs", {"BC"}},
                           {"props", {{"value", 4}}}});
    ATF_REQUIRE_EQ(last["solve"]["dof"], 0);
    ATF_REQUIRE(last["solve"]["converged"]);
    ATF_REQUIRE(near(fx.at("C").x, 10) && near(fx.at("C").y, 4));
    ATF_REQUIRE_EQ(fx.state("C"), "full");
    ATF_REQUIRE_EQ(fx.state("AB"), "full");

    // A redundant constraint makes the rectangle over-constrained.
    json over = fx.create({{"type", "parallel"}, {"refs", {"AB", "CD"}}});
    ATF_REQUIRE_EQ(over["state"], "over");
    ATF_REQUIRE(!over["solve"]["overConstraints"].empty());
    fx.run("edit.undo");
    ATF_REQUIRE_EQ(fx.state("C"), "full");
}

ATF_TEST_CASE_WITHOUT_HEAD(conflict_leaves_geometry);
ATF_TEST_CASE_BODY(conflict_leaves_geometry)
{
    Fixture fx;
    segment(fx, "L", "A", {0, 0}, "B", {10, 0});
    fx.create({{"type", "length"}, {"refs", {"L"}}});
    json bad = fx.create({{"type", "distance"}, {"refs", {"A", "B"}},
                          {"props", {{"value", 20}}}});
    ATF_REQUIRE(!bad["solve"]["converged"]);
    ATF_REQUIRE(near(fx.at("B").x, 10));
}

ATF_TEST_CASE_WITHOUT_HEAD(annotation_does_not_constrain);
ATF_TEST_CASE_BODY(annotation_does_not_constrain)
{
    Fixture fx;
    segment(fx, "L", "A", {0, 0}, "B", {3, 4});
    json a = fx.create({{"type", "length"}, {"refs", {"L"}},
                        {"props", {{"constraint", false}}}});
    ATF_REQUIRE_EQ(a["role"], "annotation");
    ATF_REQUIRE(near(a["measure"], 5));
    fx.run("feature.set", {{"id", "B"}, {"params", {6, 8}}});
    ATF_REQUIRE(near(fx.run("feature.get", {{"id", a["name"]}})
                         ["measure"],
                     10));
    // Turned into a constraint, it holds what it measures by then.
    fx.run("feature.set", {{"id", a["name"]},
                           {"props", {{"constraint", true}}}});
    fx.run("feature.set", {{"id", "B"}, {"params", {6, 0}}});
    ATF_REQUIRE(near((fx.at("B") - fx.at("A")).norm(), 10));
}

ATF_TEST_CASE_WITHOUT_HEAD(coincident_and_on_curve);
ATF_TEST_CASE_BODY(coincident_and_on_curve)
{
    Fixture fx;
    segment(fx, "L1", "A", {0, 0}, "B", {10, 0});
    segment(fx, "L2", "C", {10.5, 1}, "D", {12, 5});
    fx.create({{"type", "coincident"}, {"refs", {"B", "C"}}});
    ATF_REQUIRE(near(fx.at("B").x, fx.at("C").x));
    ATF_REQUIRE(near(fx.at("B").y, fx.at("C").y));
    fx.create({{"type", "circle"}, {"name", "K"},
               {"params", {0, 0, 5}}});
    fx.create({{"type", "point"}, {"name", "P"}, {"params", {7, 1}}});
    fx.create({{"type", "coincident"}, {"refs", {"P", "K"}}});
    // The circle is free too: the point is on it wherever it went.
    json k = fx.run("feature.get", {{"id", "K"}});
    Vec2 center{k["params"][0], k["params"][1]};
    ATF_REQUIRE(near((fx.at("P") - center).norm(), k["params"][2]));
    // Concentric: coincidence of the centers, as vertices.
    fx.create({{"type", "circle"}, {"name", "K2"},
               {"params", {1, 2, 3}}});
    fx.create({{"type", "coincident"},
               {"refs", {"center(K)", "center(K2)"}}});
    json c = fx.run("vertex.eval",
                    {{"call", "center"}, {"args", {"K2"}}});
    json c0 = fx.run("vertex.eval",
                     {{"call", "center"}, {"args", {"K"}}});
    ATF_REQUIRE(near(c["x"], c0["x"]) && near(c["y"], c0["y"]));
}

ATF_TEST_CASE_WITHOUT_HEAD(angle_to_axis_and_tangent);
ATF_TEST_CASE_BODY(angle_to_axis_and_tangent)
{
    Fixture fx;
    segment(fx, "L", "A", {0, 0}, "B", {10, 1});
    fx.create({{"type", "fixed"}, {"refs", {"A"}}});
    fx.create({{"type", "angle"},
               {"refs", {json{{"frame", "x-axis"}}, "L"}},
               {"props", {{"value", "30 deg"}}}});
    Vec2 d = fx.at("B") - fx.at("A");
    ATF_REQUIRE(near(std::atan2(d.y, d.x) * 180 / 3.14159265358979, 30));
    fx.create({{"type", "circle"}, {"name", "K"},
               {"params", {5, 6, 1}}});
    fx.create({{"type", "tangent"}, {"refs", {"L", "K"}}});
    json k = fx.run("feature.get", {{"id", "K"}});
    Vec2 c{k["params"][0], k["params"][1]};
    double r = k["params"][2];
    Vec2 u = d * (1 / d.norm());
    ATF_REQUIRE(near(std::abs(u.cross(c - fx.at("A"))), r));
}

ATF_TEST_CASE_WITHOUT_HEAD(symmetric_and_midpoint);
ATF_TEST_CASE_BODY(symmetric_and_midpoint)
{
    Fixture fx;
    fx.create({{"type", "point"}, {"name", "P"}, {"params", {1, 2}}});
    fx.create({{"type", "point"}, {"name", "Q"}, {"params", {3, 1}}});
    fx.create({{"type", "fixed"}, {"refs", {"P"}}});
    fx.create({{"type", "symmetric"},
               {"refs", {"P", "Q", json{{"frame", "y-axis"}}}}});
    ATF_REQUIRE(near(fx.at("Q").x, -1) && near(fx.at("Q").y, 2));
    segment(fx, "L", "A", {0, 0}, "B", {4, 0});
    fx.create({{"type", "point"}, {"name", "M"}, {"params", {1, 1}}});
    fx.create({{"type", "curveParameter"}, {"refs", {"M", "L"}},
               {"props", {{"value", 0.5}}}});
    Vec2 mid = (fx.at("A") + fx.at("B")) * 0.5;
    ATF_REQUIRE(near(fx.at("M").x, mid.x) && near(fx.at("M").y, mid.y));
}

ATF_TEST_CASE_WITHOUT_HEAD(guide_drives_anchored_points);
ATF_TEST_CASE_BODY(guide_drives_anchored_points)
{
    Fixture fx;
    fx.create({{"type", "guide"}, {"name", "G"}, {"params", {5}},
               {"props", {{"orientation", "horizontal"}}}});
    fx.create({{"type", "point"}, {"name", "P"}, {"params", {2, 4}}});
    // The solver moves the point onto the guide, never the guide.
    fx.create({{"type", "coincident"}, {"refs", {"P", "G"}}});
    ATF_REQUIRE(near(fx.at("P").y, 5));
    ATF_REQUIRE_EQ(fx.run("feature.get", {{"id", "G"}})["params"][0], 5.0);
    ATF_REQUIRE_EQ(fx.state("G"), "full");
    // A point fixed off the guide cannot be pulled onto it, and the
    // guide does not give way: the anchoring is reported in conflict.
    fx.create({{"type", "point"}, {"name", "Q"}, {"params", {0, 1}}});
    fx.create({{"type", "fixed"}, {"refs", {"Q"}}});
    json c = fx.create({{"type", "coincident"}, {"refs", {"Q", "G"}}});
    ATF_REQUIRE(!c["solve"]["converged"]);
    ATF_REQUIRE_EQ(fx.run("feature.get", {{"id", "G"}})["params"][0], 5.0);
    fx.run("edit.undo");
    // Moving the guide moves the point, not the other way round.
    fx.run("feature.set", {{"id", "G"}, {"params", {8}}});
    ATF_REQUIRE(near(fx.at("P").y, 8));
    ATF_REQUIRE(near(fx.run("feature.get", {{"id", "G"}})["params"][0],
                     8));
}

ATF_TEST_CASE_WITHOUT_HEAD(anonymous_promoted_and_released);
ATF_TEST_CASE_BODY(anonymous_promoted_and_released)
{
    Fixture fx;
    json p = fx.create({{"type", "point"}, {"anonymous", true},
                        {"params", {0, 0}}});
    std::string id = p["id"];
    segment(fx, "L1", "A", {5, 5}, "B", {9, 9});
    fx.create({{"type", "line"}, {"name", "L2"}, {"refs", {id, "A"}}});
    fx.create({{"type", "line"}, {"name", "L3"}, {"refs", {id, "B"}}});
    fx.run("feature.delete", {{"ids", {"L2"}}});
    fx.run("feature.get", {{"id", id}}); // L3 still holds it
    fx.run("feature.delete", {{"ids", {"L3"}}});
    ATF_REQUIRE_EQ(errorCode(fx, "feature.get", {{"id", id}}),
                   "unknown-feature");
    json q = fx.create({{"type", "point"}, {"anonymous", true},
                        {"params", {1, 1}}});
    json moved = fx.run("feature.set", {{"id", q["id"]},
                                         {"params", {2, 2}}});
    ATF_REQUIRE(!moved.contains("anonymous"));
    ATF_REQUIRE_EQ(moved["name"], "Point1");
}

ATF_TEST_CASE_WITHOUT_HEAD(delete_cascade_and_save);
ATF_TEST_CASE_BODY(delete_cascade_and_save)
{
    Fixture fx;
    segment(fx, "L", "A", {0, 0}, "B", {10, 0});
    fx.create({{"type", "horizontal"}, {"refs", {"L"}}});
    json check = fx.run("feature.deleteCheck", {{"ids", {"A"}}});
    ATF_REQUIRE_EQ(check["conflicts"].size(), 1u);
    ATF_REQUIRE_EQ(errorCode(fx, "feature.delete", {{"ids", {"A"}}}),
                   "has-dependents");
    json del = fx.run("feature.delete",
                      {{"ids", {"A"}}, {"cascade", true}});
    ATF_REQUIRE_EQ(del["deleted"].size(), 3u);
    fx.run("edit.undo");
    fx.run("document.save", {{"path", "d.json"}});
    Fixture other;
    ATF_REQUIRE_EQ(errorCode(other, "document.open", {{"path", "d.json"}}),
                   "file-in-use");
    json ro = other.run("document.open",
                        {{"path", "d.json"}, {"readOnly", true}});
    ATF_REQUIRE_EQ(ro["features"], 4);
    ATF_REQUIRE(near(other.at("B").x, 10));
}

// @impl 0f87-6b1b-e203-3d24
// Drawings saved by each earlier generation of the file format open with
// this code as the build that saved them saw them, in the C locale and
// in a French one (decimal comma); saved again, they read the same.
ATF_TEST_CASE_WITHOUT_HEAD(legacy_drawings);
ATF_TEST_CASE_BODY(legacy_drawings)
{
    // A check that says which drawing and feature failed.
    auto need = [](bool ok, const std::string &what) {
        if (!ok)
            ATF_FAIL(what);
    };
    // Opens a file, failing the test, not aborting it, if it cannot.
    auto open = [&need](Fixture &fx, const std::string &path,
                        const std::string &at) {
        try {
            fx.run("document.open", {{"path", path}});
        } catch (const Error &e) {
            need(false, at + ", " + path + " not opened: " + e.what());
        }
    };
    auto features = [](Fixture &fx) {
        json list = fx.run("feature.list");
        return list.is_object() ? list["features"] : list;
    };
    const std::string was = std::setlocale(LC_NUMERIC, nullptr);
    for (const char *locale : {"C", "fr_FR.UTF-8", "French_France"}) {
        if (!std::setlocale(LC_NUMERIC, locale))
            continue; // not on this system
        for (const legacy::Drawing &d : legacy::drawings) {
            const std::string at = std::string(d.commit) + ", " + locale;
            std::ofstream(d.commit + std::string(".json"),
                          std::ios::binary)
                << d.file;
            json expect = json::parse(d.expect);
            json read;
            {
                Fixture fx;
                open(fx, d.commit + std::string(".json"), at);
                need(fx.session->document().unit() == "cm", at);
                read = features(fx);
                // What links the drawing, as the old file has it: the
                // references, anchors, settings, layers and tabs.
                const json file = json::parse(d.file);
                const json now = documentToJson(fx.session->document());
                std::map<std::string, json> byId;
                for (const json &f : now["features"])
                    byId[f["id"]] = f;
                for (const json &f : file["features"]) {
                    const std::string what = at + ", " + f.dump();
                    need(byId.count(f["id"]) > 0, what);
                    const json &n = byId[f["id"]];
                    for (const char *k :
                         {"type", "name", "refs", "anchors", "layer",
                          "anonymous", "construction", "active", "hidden"})
                        need(f.value(k, json()) == n.value(k, json()) ||
                                 (std::string(k) == "layer" &&
                                  !f.contains(k)),
                             what + " " + k);
                    const json props = f.value("props", json::object());
                    for (const auto &[k, v] : props.items())
                        need(n.value("props", json::object())
                                     .value(k, json()) == v,
                             what + " props." + k);
                }
                if (file.contains("tabs")) {
                    need(now["tabs"] == file["tabs"], at + ", tabs");
                    need(now["activeTab"] == file["activeTab"],
                         at + ", active tab");
                } else {
                    need(now["tabs"].size() == 1, at + ", one tab");
                }
                fx.run("document.save",
                       {{"path", d.commit + std::string("-again.json")},
                        {"force", true}});
            }
            need(read.size() == expect.size(), at);
            for (const json &e : expect) {
                auto f = std::find_if(read.begin(), read.end(),
                                      [&](const json &r) {
                                          return r["id"] == e["id"];
                                      });
                const std::string what = at + ", " + e.dump();
                need(f != read.end(), what);
                for (const char *k : {"type", "name", "anonymous",
                                      "construction", "active", "hidden"})
                    if (e.contains(k))
                        need((*f)[k] == e[k], what);
                need((*f)["params"].size() == e["params"].size(), what);
                for (std::size_t i = 0; i < e["params"].size(); ++i)
                    need(near((*f)["params"][i].get<double>(),
                                         e["params"][i].get<double>()),
                                    what);
            }
            Fixture again;
            open(again, d.commit + std::string("-again.json"), at);
            need(features(again) == read, at);
        }
    }
    std::setlocale(LC_NUMERIC, was.c_str());
}

ATF_TEST_CASE_WITHOUT_HEAD(last_input_gives_way);
ATF_TEST_CASE_BODY(last_input_gives_way)
{
    Fixture fx;
    fx.create({{"type", "point"}, {"name", "A"}, {"params", {0, 0}}});
    fx.create({{"type", "point"}, {"name", "B"}, {"params", {10, 3}}});
    fx.create({{"type", "horizontal"}, {"refs", {"A", "B"}}});
    ATF_REQUIRE(near(fx.at("A").y, 0) && near(fx.at("B").y, 0));
    fx.run("edit.undo");
    fx.create({{"type", "horizontal"}, {"refs", {"B", "A"}}});
    ATF_REQUIRE(near(fx.at("A").y, 3) && near(fx.at("B").y, 3));
    fx.run("edit.undo");
    // Through a line: its end point gives way, its start stays.
    fx.create({{"type", "line"}, {"name", "L"}, {"refs", {"A", "B"}}});
    fx.create({{"type", "horizontal"}, {"refs", {"L"}}});
    ATF_REQUIRE(near(fx.at("A").y, 0) && near(fx.at("B").y, 0));
    ATF_REQUIRE(near(fx.at("A").x, 0) && near(fx.at("B").x, 10));
}

ATF_TEST_CASE_WITHOUT_HEAD(newest_gives_way);
ATF_TEST_CASE_BODY(newest_gives_way)
{
    Fixture fx;
    fx.create({{"type", "point"}, {"name", "A"}, {"params", {0, 0}}});
    fx.create({{"type", "point"}, {"name", "B"}, {"params", {10, 0}}});
    fx.create({{"type", "distance"}, {"name", "D"},
               {"refs", {"A", "B"}}});
    // Editing the value holds nothing geometric: the newest point moves.
    fx.run("feature.set", {{"id", "D"}, {"props", {{"value", 20}}}});
    ATF_REQUIRE(near(fx.at("A").x, 0) && near(fx.at("A").y, 0));
    ATF_REQUIRE(near(fx.at("B").x, 20) && near(fx.at("B").y, 0));
    // A held edit wins over age: moving B drags nothing but itself...
    fx.run("feature.set", {{"id", "B"}, {"params", {0, 20}}});
    ATF_REQUIRE(near(fx.at("A").x, 0) && near(fx.at("A").y, 0));
    // ...and when B alone cannot satisfy, the older A follows.
    fx.create({{"type", "fixed"}, {"refs", {"B"}}});
    fx.run("feature.set", {{"id", "D"}, {"props", {{"value", 5}}}});
    ATF_REQUIRE(near(fx.at("B").x, 0) && near(fx.at("B").y, 20));
    ATF_REQUIRE(near((fx.at("B") - fx.at("A")).norm(), 5));
}

ATF_TEST_CASE_WITHOUT_HEAD(displacement_ignores_units);
ATF_TEST_CASE_BODY(displacement_ignores_units)
{
    // The same drawing in mm and in m gives the same result.
    double xs[2];
    for (int i = 0; i < 2; ++i) {
        Fixture fx;
        double k = i == 0 ? 1 : 0.001;
        fx.run("document.setUnit", {{"unit", i == 0 ? "mm" : "m"}});
        fx.create({{"type", "arc"}, {"name", "K"},
                   {"params", {0, 0, 50 * k, 0, 90}}});
        fx.create({{"type", "point"}, {"name", "P"},
                   {"params", {60 * k, 10 * k}}});
        fx.create({{"type", "coincident"}, {"refs", {"end(K)", "P"}}});
        // P gives way first and alone can satisfy: K is unchanged.
        json kj = fx.run("feature.get", {{"id", "K"}});
        ATF_REQUIRE(near(kj["params"][4], 90));
        fx.run("edit.undo");
        fx.create({{"type", "coincident"}, {"refs", {"P", "end(K)"}}});
        kj = fx.run("feature.get", {{"id", "K"}});
        xs[i] = kj["params"][4];
        ATF_REQUIRE(near(fx.at("P").x, 60 * k));
    }
    ATF_REQUIRE(near(xs[0], xs[1]));
}

namespace {

json guide(Fixture &fx, const std::string &name, const char *o, double at)
{
    return fx.create({{"type", "guide"}, {"name", name}, {"params", {at}},
                      {"props", {{"orientation", o}}}});
}

/// An anonymous point at the intersection of two curves.
std::string crossing(Fixture &fx, const std::string &a,
                     const std::string &b)
{
    json p = fx.create({{"type", "point"}, {"anonymous", true},
                        {"anchors", {a, b}}});
    return p["id"];
}

Vec2 atId(Fixture &fx, const std::string &id)
{
    json f = fx.run("feature.get", {{"id", id}});
    return {f["params"][0], f["params"][1]};
}

std::vector<std::string> names(const json &list)
{
    std::vector<std::string> v;
    for (const json &f : list)
        v.push_back(f["name"]);
    return v;
}

} // namespace

ATF_TEST_CASE_WITHOUT_HEAD(guide_anchor_and_removal);
ATF_TEST_CASE_BODY(guide_anchor_and_removal)
{
    Fixture fx;
    guide(fx, "H", "horizontal", 10);
    guide(fx, "V", "vertical", 30);
    std::string x = crossing(fx, "H", "V");
    ATF_REQUIRE(near(atId(fx, x).x, 30) && near(atId(fx, x).y, 10));
    fx.create({{"type", "point"}, {"name", "P"}, {"params", {5, 9}},
               {"anchors", {"H"}}});
    ATF_REQUIRE(near(fx.at("P").y, 10) && near(fx.at("P").x, 5));
    fx.create({{"type", "line"}, {"name", "L"}, {"refs", {x, "P"}}});
    fx.run("feature.set", {{"id", "H"}, {"params", {20}}});
    ATF_REQUIRE(near(atId(fx, x).y, 20) && near(fx.at("P").y, 20));
    ATF_REQUIRE_EQ(fx.state("H"), "full");
    // Removing a guide frees what was anchored to it, in place.
    fx.run("feature.delete", {{"ids", {"H"}}});
    ATF_REQUIRE(near(fx.at("P").y, 20));
    json p = fx.run("feature.get", {{"id", "P"}});
    ATF_REQUIRE(!p.contains("anchors"));
    json freed = fx.run("feature.get", {{"id", x}});
    ATF_REQUIRE(freed["anonymous"] == true);
    ATF_REQUIRE_EQ(freed["anchors"].size(), 1u);
    fx.run("edit.undo");
    ATF_REQUIRE_EQ(fx.run("feature.get", {{"id", "P"}})["anchors"].size(),
                   1u);
}

ATF_TEST_CASE_WITHOUT_HEAD(split_line);
ATF_TEST_CASE_BODY(split_line)
{
    Fixture fx;
    segment(fx, "Line1", "A", {0, 0}, "B", {30, 0});
    fx.create({{"type", "horizontal"}, {"name", "Hz"},
               {"refs", {"Line1"}}});
    json r = fx.run("geometry.split",
                    {{"id", "Line1"}, {"at", {{10, 1}, {20, -1}}}});
    ATF_REQUIRE(names(r["parts"]) ==
                (std::vector<std::string>{"Line1.1", "Line1.2",
                                          "Line1.3"}));
    json l1 = fx.run("feature.get", {{"id", "Line1"}});
    ATF_REQUIRE(l1["active"] == false);
    // A feature that used the line still has it as input.
    ATF_REQUIRE(fx.run("feature.get", {{"id", "Hz"}})["refs"][0] ==
                l1["id"]);
    json p1 = fx.run("feature.get", {{"id", "Line1.1"}});
    json p2 = fx.run("feature.get", {{"id", "Line1.2"}});
    ATF_REQUIRE(p1["refs"][2] == p2["refs"][1]); // a shared point
    ATF_REQUIRE(near(p1["vertices"]["end"][0], 10) &&
                near(p1["vertices"]["end"][1], 0));
    json shared = fx.run("feature.get", {{"id", p1["refs"][2]}});
    ATF_REQUIRE(shared["anonymous"] == true);
    ATF_REQUIRE(shared["anchors"][0] == l1["id"]);
}

ATF_TEST_CASE_WITHOUT_HEAD(cut_and_relimit);
ATF_TEST_CASE_BODY(cut_and_relimit)
{
    Fixture fx;
    segment(fx, "L", "A", {0, 0}, "B", {10, 0});
    segment(fx, "C", "C1", {4, -5}, "C2", {4, 5});
    json r = fx.run("geometry.cut", {{"id", "L"}, {"cutter", "C"}});
    ATF_REQUIRE_EQ(r["parts"].size(), 2u);
    json part = fx.run("feature.get", {{"id", "L.1"}});
    ATF_REQUIRE(near(part["vertices"]["end"][0], 4));
    // The crossing follows the cutter.
    fx.run("feature.set", {{"id", "C1"}, {"params", {6, -5}}});
    fx.run("feature.set", {{"id", "C2"}, {"params", {6, 5}}});
    part = fx.run("feature.get", {{"id", "L.1"}});
    ATF_REQUIRE(near(part["vertices"]["end"][0], 6));
    // Deleting the cutter: the parts depend on it through the cut.
    json check = fx.run("feature.deleteCheck", {{"ids", {"C"}}});
    std::set<std::string> conflicting;
    for (const json &c : check["conflicts"])
        conflicting.insert(c["name"].get<std::string>());
    ATF_REQUIRE(conflicting.count("L.1") && conflicting.count("L.2"));

    // A line cut by a circle: three parts.
    segment(fx, "M", "M1", {-10, 20}, "M2", {10, 20});
    fx.create({{"type", "circle"}, {"name", "K"},
               {"params", {0, 20, 5}}});
    r = fx.run("geometry.cut", {{"id", "M"}, {"cutter", "K"}});
    ATF_REQUIRE_EQ(r["parts"].size(), 3u);
    // Relimit keeps the part nearest to the pick.
    segment(fx, "N", "N1", {0, 40}, "N2", {10, 40});
    r = fx.run("geometry.relimit",
               {{"id", "N"}, {"at", {{3, 40}}}, {"keep", {8, 41}}});
    ATF_REQUIRE_EQ(r["parts"].size(), 1u);
    json kept = fx.run("feature.get", {{"id", r["parts"][0]["id"]}});
    ATF_REQUIRE(near(kept["vertices"]["start"][0], 3) &&
                near(kept["vertices"]["end"][0], 10));
    ATF_REQUIRE_EQ(errorCode(fx, "geometry.cut",
                             {{"id", "N1"}, {"cutter", "K"}}),
                   "unsupported");
}

ATF_TEST_CASE_WITHOUT_HEAD(cut_circle_gives_arcs);
ATF_TEST_CASE_BODY(cut_circle_gives_arcs)
{
    Fixture fx;
    fx.create({{"type", "circle"}, {"name", "K"}, {"params", {0, 0, 5}}});
    segment(fx, "L", "A", {-10, 0}, "B", {10, 0});
    json r = fx.run("geometry.cut", {{"id", "K"}, {"cutter", "L"}});
    ATF_REQUIRE_EQ(r["parts"].size(), 2u);
    json a1 = fx.run("feature.get", {{"id", "K.1"}});
    json a2 = fx.run("feature.get", {{"id", "K.2"}});
    ATF_REQUIRE_EQ(a1["type"], "arc");
    ATF_REQUIRE(a1["refs"][3] == a2["refs"][2]); // ends are shared
    ATF_REQUIRE(near(a1["vertices"]["start"][0], 5));
    ATF_REQUIRE(near(a1["vertices"]["end"][0], -5));
    ATF_REQUIRE(fx.run("solver.solve")["overConstraints"].empty());
    // The arcs keep the circle's geometry: resizing it resizes them,
    // about the same center.
    fx.create({{"type", "length"}, {"name", "R"}, {"refs", {"K"}},
               {"props", {{"value", 8}}}});
    json k = fx.run("feature.get", {{"id", "K"}});
    Vec2 c{k["params"][0], k["params"][1]};
    ATF_REQUIRE(near(c.x, 0) && near(c.y, 0));
    ATF_REQUIRE(near(k["params"][2], 8));
    for (const char *arc : {"K.1", "K.2"}) {
        json a = fx.run("feature.get", {{"id", arc}});
        for (const char *v : {"start", "end"}) {
            Vec2 e{a["vertices"][v][0], a["vertices"][v][1]};
            ATF_REQUIRE(near((e - c).norm(), 8));
            ATF_REQUIRE(near(e.y, 0)); // still on the cutter
        }
    }
    // Changing the value keeps the center too.
    fx.run("feature.set", {{"id", "R"}, {"props", {{"value", 3}}}});
    k = fx.run("feature.get", {{"id", "K"}});
    ATF_REQUIRE(near(k["params"][0], 0) && near(k["params"][1], 0));
    ATF_REQUIRE(near(fx.run("feature.get",
                            {{"id", "K.1"}})["vertices"]["start"][0],
                     3));
    // A center point is kept as well, unless that cannot work.
    fx.create({{"type", "point"}, {"name", "O"}, {"params", {20, 20}}});
    fx.create({{"type", "circle"}, {"name", "Q"}, {"refs", {"O"}},
               {"params", {2}}});
    fx.create({{"type", "point"}, {"name", "T"}, {"params", {24, 20}}});
    fx.create({{"type", "fixed"}, {"refs", {"T"}}});
    fx.create({{"type", "coincident"}, {"refs", {"T", "Q"}}});
    ATF_REQUIRE(near((fx.at("T") - fx.at("O")).norm(), 4));
    json rq = fx.create({{"type", "length"}, {"refs", {"Q"}},
                         {"props", {{"value", 5}}}});
    ATF_REQUIRE(rq["solve"]["converged"]); // the center was released
    ATF_REQUIRE(near((fx.at("T") - fx.at("O")).norm(), 5));
    // An arc of the cut circle splits again; its ends stay shared.
    json k1 = fx.run("feature.get", {{"id", "K.1"}});
    r = fx.run("geometry.split", {{"id", "K.1"}, {"at", {{0, 8}}}});
    ATF_REQUIRE_EQ(r["parts"].size(), 2u);
    json p1 = fx.run("feature.get", {{"id", "K.1.1"}});
    json p2 = fx.run("feature.get", {{"id", "K.1.2"}});
    ATF_REQUIRE(p1["refs"][2] == k1["refs"][2]);
    ATF_REQUIRE(p1["refs"][3] == p2["refs"][2]);
    ATF_REQUIRE(p2["refs"][3] == k1["refs"][3]);
    ATF_REQUIRE(near(p1["vertices"]["end"][0], 0) &&
                near(p1["vertices"]["end"][1], 3));
}

ATF_TEST_CASE_WITHOUT_HEAD(cut_arcs);
ATF_TEST_CASE_BODY(cut_arcs)
{
    Fixture fx;
    // An arc of its own: center, radius, angles.
    fx.create({{"type", "arc"}, {"name", "R"},
               {"params", {0, 0, 10, 0, 180}}});
    segment(fx, "V", "V1", {5, -20}, "V2", {5, 20});
    json r = fx.run("geometry.cut", {{"id", "R"}, {"cutter", "V"}});
    ATF_REQUIRE_EQ(r["parts"].size(), 2u); // one crossing within it
    json a = fx.run("feature.get", {{"id", "R.1"}});
    json b = fx.run("feature.get", {{"id", "R.2"}});
    ATF_REQUIRE(near(a["vertices"]["start"][0], 10));
    ATF_REQUIRE(near(a["vertices"]["end"][0], 5));
    ATF_REQUIRE(a["refs"][3] == b["refs"][2]);
    ATF_REQUIRE(near(b["vertices"]["end"][0], -10));
    ATF_REQUIRE(fx.run("solver.solve")["converged"]);
    // The cut follows the cutter.
    fx.run("feature.set", {{"id", "V1"}, {"params", {-5, -20}}});
    fx.run("feature.set", {{"id", "V2"}, {"params", {-5, 20}}});
    a = fx.run("feature.get", {{"id", "R.1"}});
    ATF_REQUIRE(near(a["vertices"]["end"][0], -5));
    // Relimit keeps the part nearest the pick.
    fx.create({{"type", "arc"}, {"name", "S"},
               {"params", {50, 0, 10, 0, 90}}});
    r = fx.run("geometry.relimit",
               {{"id", "S"}, {"at", {{50, 20}, {60, 10}}},
                {"keep", {58, 9}}});
    ATF_REQUIRE_EQ(r["parts"].size(), 1u);
    json kept = fx.run("feature.get", {{"id", r["parts"][0]["id"]}});
    ATF_REQUIRE(near(kept["vertices"]["start"][0], 50 + 10 * std::sqrt(0.5)));
    ATF_REQUIRE(near(kept["vertices"]["end"][0], 50));
    // A cut outside the arc is none.
    ATF_REQUIRE_EQ(errorCode(fx, "geometry.split",
                             {{"id", "S"}, {"at", {{50, -10}}}}),
                   "no-intersection");
}

ATF_TEST_CASE_WITHOUT_HEAD(symmetry_feature);
ATF_TEST_CASE_BODY(symmetry_feature)
{
    Fixture fx;
    segment(fx, "L", "A", {1, 1}, "B", {3, 2});
    fx.create({{"type", "horizontal"}, {"refs", {"L"}}});
    json once = fx.run("geometry.symmetry",
                       {{"ids", {"L"}},
                        {"about", json{{"frame", "y-axis"}}}});
    ATF_REQUIRE_EQ(once["created"].size(), 3u); // 2 points and a line
    ATF_REQUIRE(once["constraints"].empty()); // and no constraint copied
    std::string copy = once["created"][2]["name"];
    json c = fx.run("feature.get", {{"id", copy}});
    ATF_REQUIRE(near(c["vertices"]["start"][0], -fx.at("A").x));
    json kept = fx.run("geometry.symmetry",
                       {{"ids", {"L"}}, {"about", json{{"frame", "origin"}}},
                        {"constrained", true}});
    ATF_REQUIRE_EQ(kept["constraints"].size(), 2u);
    fx.run("feature.set", {{"id", "B"}, {"params", {7, 2}}});
    std::string other = kept["created"][2]["name"];
    c = fx.run("feature.get", {{"id", other}});
    ATF_REQUIRE(near(c["vertices"]["end"][0], -7));
    ATF_REQUIRE(near(c["vertices"]["end"][1], -2));
}

ATF_TEST_CASE_WITHOUT_HEAD(duplicate_copy_paste);
ATF_TEST_CASE_BODY(duplicate_copy_paste)
{
    Fixture fx;
    segment(fx, "L", "A", {0, 0}, "B", {10, 0});
    fx.create({{"type", "length"}, {"refs", {"L"}}});
    json d = fx.run("edit.duplicate",
                    {{"ids", {"L"}}, {"offset", {2, -3}}});
    ATF_REQUIRE_EQ(d["created"].size(), 3u);
    ATF_REQUIRE_EQ(fx.run("feature.list",
                          {{"type", "length"}}).size(), 1u);
    json dl = fx.run("feature.get", {{"id", d["created"][2]["id"]}});
    ATF_REQUIRE(near(dl["vertices"]["start"][0], 2) &&
                near(dl["vertices"]["start"][1], -3));
    fx.run("edit.copy", {{"ids", {"L"}}});
    json p = fx.run("edit.paste");
    json pl = fx.run("feature.get", {{"id", p["created"][2]["id"]}});
    ATF_REQUIRE(near(pl["vertices"]["end"][0], 10) &&
                near(pl["vertices"]["end"][1], 0)); // no offset
    ATF_REQUIRE(pl["name"] != "L"); // the name is taken
    // Cut: into the clipboard, out of the drawing; paste brings it back.
    fx.run("edit.cut", {{"ids", {pl["name"]}}});
    ATF_REQUIRE_EQ(errorCode(fx, "feature.get", {{"id", pl["name"]}}),
                   "unknown-feature");
    fx.run("edit.paste");
    ATF_REQUIRE(fx.run("feature.get", {{"id", pl["name"]}})["type"] ==
                "line");
}

// @impl 0f87-6b1c-26e7-0de1
ATF_TEST_CASE_WITHOUT_HEAD(custom_attributes);
ATF_TEST_CASE_BODY(custom_attributes)
{
    Fixture fx;
    fx.run("document.setUnit", {{"unit", "mm"}});
    segment(fx, "L", "A", {0, 0}, "B", {10, 0});
    auto attrs = [&](const std::string &id) {
        return fx.run("feature.get", {{"id", id}})
            .value("attributes", json::array());
    };
    // Each type, given as typed: a length in another unit, an angle,
    // a yes; read whatever the locale.
    const char *old = std::setlocale(LC_NUMERIC, nullptr);
    const std::string saved = old ? old : "C";
    if (!std::setlocale(LC_NUMERIC, "fr_FR.UTF-8"))
        std::setlocale(LC_NUMERIC, "French_France");
    fx.run("attribute.set", {{"id", "L"}, {"name", "count"},
                             {"type", "integer"}, {"value", "12"}});
    fx.run("attribute.set", {{"id", "L"}, {"name", "ratio"},
                             {"type", "real"}, {"value", "0.25"}});
    fx.run("attribute.set", {{"id", "L"}, {"name", "depth"},
                             {"type", "length"}, {"value", "1.5 cm"}});
    fx.run("attribute.set", {{"id", "L"}, {"name", "slope"},
                             {"type", "angle"}, {"value", "0.5 rad"}});
    fx.run("attribute.set", {{"id", "L"}, {"name", "bought"},
                             {"type", "boolean"}, {"value", "yes"}});
    fx.run("attribute.set", {{"id", "L"}, {"name", "note"},
                             {"type", "text"}, {"value", "Ø 1,5 « x »"}});
    std::setlocale(LC_NUMERIC, saved.c_str());
    json a = attrs("L");
    ATF_REQUIRE_EQ(a.size(), 6u); // in the order added
    ATF_REQUIRE_EQ(a[0]["name"], "count");
    ATF_REQUIRE(a[0]["value"].is_number_integer() && a[0]["value"] == 12);
    ATF_REQUIRE(near(a[1]["value"], 0.25));
    ATF_REQUIRE(near(a[2]["value"], 15)); // in the drawing's mm
    ATF_REQUIRE(near(a[3]["value"], 0.5 * 180 / std::numbers::pi));
    ATF_REQUIRE_EQ(a[4]["value"], true);
    ATF_REQUIRE_EQ(a[5]["value"], "Ø 1,5 « x »");
    // Wrong values, a missing type, a taken name: refused, unchanged.
    ATF_REQUIRE_EQ(errorCode(fx, "attribute.set",
                             {{"id", "L"}, {"name", "count"},
                              {"value", "1.5"}}),
                   "bad-value");
    ATF_REQUIRE_EQ(errorCode(fx, "attribute.set",
                             {{"id", "L"}, {"name", "x"},
                              {"value", 1}}),
                   "bad-params");
    ATF_REQUIRE_EQ(errorCode(fx, "attribute.set",
                             {{"id", "L"}, {"name", "x"},
                              {"type", "colour"}, {"value", 1}}),
                   "bad-value");
    ATF_REQUIRE_EQ(errorCode(fx, "attribute.set",
                             {{"id", "L"}, {"name", "bought"},
                              {"value", "maybe"}}),
                   "bad-value");
    ATF_REQUIRE_EQ(errorCode(fx, "attribute.rename",
                             {{"id", "L"}, {"name", "count"},
                              {"to", "ratio"}}),
                   "name-taken");
    ATF_REQUIRE_EQ(attrs("L"), a);
    // A type changed alone converts the value.
    fx.run("attribute.set", {{"id", "L"}, {"name", "count"},
                             {"type", "text"}});
    ATF_REQUIRE_EQ(attrs("L")[0]["value"], "12");
    fx.run("attribute.set", {{"id", "L"}, {"name", "count"},
                             {"type", "real"}});
    ATF_REQUIRE(near(attrs("L")[0]["value"], 12));
    // Renamed in place, deleted; each an undoable step.
    fx.run("attribute.rename", {{"id", "L"}, {"name", "count"},
                                {"to", "pieces"}});
    ATF_REQUIRE_EQ(attrs("L")[0]["name"], "pieces");
    fx.run("attribute.delete", {{"id", "L"}, {"name", "ratio"}});
    ATF_REQUIRE_EQ(attrs("L").size(), 5u);
    fx.run("edit.undo");
    ATF_REQUIRE_EQ(attrs("L")[1]["name"], "ratio");
    ATF_REQUIRE_EQ(errorCode(fx, "attribute.delete",
                             {{"id", "L"}, {"name", "none"}}),
                   "unknown-attribute");
    const json all = attrs("L");
    // Copy and paste, duplicate, a split: the attributes follow.
    fx.run("edit.copy", {{"ids", {"L"}}});
    json p = fx.run("edit.paste");
    ATF_REQUIRE_EQ(attrs(p["created"][2]["id"]), all);
    json d = fx.run("edit.duplicate", {{"ids", {"L"}}, {"offset", {0, 5}}});
    ATF_REQUIRE_EQ(attrs(d["created"][2]["id"]), all);
    json parts = fx.run("geometry.split", {{"id", "L"}, {"at", {{5, 0}}}});
    ATF_REQUIRE_EQ(attrs(parts["parts"][1]["id"]), all);
    // Given at creation; saved and read back.
    fx.create({{"type", "point"}, {"name", "P"}, {"params", {1, 2}},
               {"attributes", {{{"name", "mark"}, {"type", "text"},
                                {"value", "datum"}}}}});
    fx.run("document.save", {{"path", "attributes.json"}});
    std::ifstream in("attributes.json");
    const json file = json::parse(in);
    ATF_REQUIRE_EQ(file["schema_version"], 3);
    // A copy: the drawing is held by the session that saved it.
    std::ofstream("attributes-copy.json") << file.dump();
    Fixture again;
    again.run("document.open", {{"path", "attributes-copy.json"}});
    ATF_REQUIRE_EQ(again.run("feature.get", {{"id", "L"}})["attributes"],
                   fx.run("feature.get", {{"id", "L"}})["attributes"]);
    ATF_REQUIRE_EQ(
        again.run("feature.get", {{"id", "P"}})["attributes"][0]["value"],
        "datum");
}

// @impl 0f87-6b1c-26e7-7408
ATF_TEST_CASE_WITHOUT_HEAD(feature_graphics);
ATF_TEST_CASE_BODY(feature_graphics)
{
    Fixture fx;
    segment(fx, "L", "A", {0, 0}, "B", {10, 0});
    fx.create({{"type", "circle"}, {"name", "C"}, {"params", {0, 0, 3}}});
    auto style = [&](const std::string &id) {
        return fx.run("feature.get", {{"id", id}})
            .value("style", json::object());
    };
    // Several features at once; a point its symbol.
    fx.run("feature.style", {{"ids", {"L", "C"}},
                             {"style", {{"color", "#c03020"},
                                        {"line", "dash-dot"},
                                        {"width", 2.5}}}});
    fx.run("feature.style",
           {{"ids", {"A"}}, {"style", {{"point", "big-dot"}, {"size", 6}}}});
    ATF_REQUIRE_EQ(style("C"), (json{{"color", "#c03020"},
                                     {"line", "dash-dot"},
                                     {"width", 2.5}}));
    ATF_REQUIRE_EQ(style("A")["point"], "big-dot");
    // A null resets a setting; bad ones change nothing anywhere.
    fx.run("feature.style", {{"ids", {"C"}}, {"style", {{"line", nullptr}}}});
    ATF_REQUIRE(!style("C").contains("line"));
    for (const json &bad :
         {json{{"color", "red"}}, json{{"line", "wavy"}},
          json{{"width", 0}}, json{{"size", 1000}}, json{{"glow", true}}})
        ATF_REQUIRE_EQ(errorCode(fx, "feature.style",
                                 {{"ids", {"L", "C"}}, {"style", bad}}),
                       "bad-style");
    ATF_REQUIRE_EQ(style("L")["line"], "dash-dot");
    // Constraints and annotations have none.
    fx.create({{"type", "length"}, {"name", "D"}, {"refs", {"L"}}});
    ATF_REQUIRE_EQ(errorCode(fx, "feature.style",
                             {{"ids", {"L", "D"}},
                              {"style", {{"color", "#000000"}}}}),
                   "no-style");
    ATF_REQUIRE_EQ(style("L")["color"], "#c03020");
    // Undone; copied; split; saved and read back.
    fx.run("feature.style", {{"ids", {"L"}}, {"style", {{"width", 4}}}});
    fx.run("edit.undo");
    ATF_REQUIRE(near(style("L")["width"], 2.5));
    const json was = style("L");
    fx.run("edit.copy", {{"ids", {"L"}}});
    json p = fx.run("edit.paste");
    ATF_REQUIRE_EQ(style(p["created"][2]["id"]), was);
    ATF_REQUIRE_EQ(style(p["created"][0]["id"])["point"], "big-dot");
    json parts = fx.run("geometry.split", {{"id", "L"}, {"at", {{5, 0}}}});
    ATF_REQUIRE_EQ(style(parts["parts"][0]["id"]), was);
    fx.run("document.save", {{"path", "graphics.json"}});
    std::ifstream in("graphics.json");
    json j = json::parse(in);
    std::ofstream("graphics-copy.json") << j.dump();
    Fixture again;
    again.run("document.open", {{"path", "graphics-copy.json"}});
    ATF_REQUIRE_EQ(again.run("feature.get", {{"id", "C"}})["style"],
                   style("C"));
    // A damaged file is refused, not drawn wrongly.
    for (json &f : j["features"])
        if (f.value("name", "") == "C")
            f["style"]["line"] = "wavy";
    std::ofstream("bad.json") << j.dump();
    ATF_REQUIRE_EQ(errorCode(again, "document.open", {{"path", "bad.json"}}),
                   "bad-file");
}

// @impl 0f87-6b1c-3f2d-be22
// @impl 0f87-6b1f-f1df-5886
ATF_TEST_CASE_WITHOUT_HEAD(snap_along_onto_curve);
ATF_TEST_CASE_BODY(snap_along_onto_curve)
{
    Fixture fx;
    segment(fx, "V", "A", {10, -10}, "B", {10, 10});
    segment(fx, "S", "C", {30, 1}, "D", {30, 10});
    fx.create({{"type", "circle"}, {"name", "K"}, {"params", {50, 0, 5}}});
    auto snap = [&](Vec2 at, const char *on) {
        return fx.run("input.snap",
                      {{"at", {at.x, at.y}}, {"from", {0, 0}}, {"on", on}});
    };
    auto at = [](const json &r, double x, double y) {
        return std::abs(r["at"][0].get<double>() - x) < 1e-9 &&
               std::abs(r["at"][1].get<double>() - y) < 1e-9;
    };
    // Horizontal kept: onto the line where y = 0, not where the mouse
    // is on it.
    json r = snap({9.8, 3}, "V");
    ATF_REQUIRE(r.value("on", false) && at(r, 10, 0));
    ATF_REQUIRE_EQ(r["angle"], 0.0);
    // At 45 degrees.
    r = snap({9.9, 9}, "V");
    ATF_REQUIRE(r.value("on", false) && at(r, 10, 10));
    // A circle: the meeting nearer the mouse.
    ATF_REQUIRE(at(snap({45.2, 1}, "K"), 45, 0));
    ATF_REQUIRE(at(snap({54.8, -1}, "K"), 55, 0));
    // Missed (the segment does not reach y = 0): the plain quantized
    // input, not on the curve; here the grid point is nearer.
    r = snap({29.8, 1.5}, "S");
    ATF_REQUIRE(!r.contains("on") && at(r, 30, 2));
    // Behind the start: missed too.
    r = snap({-9.8, 0.5}, "V");
    ATF_REQUIRE(!r.contains("on"));
}

ATF_TEST_CASE_WITHOUT_HEAD(point_markers);
ATF_TEST_CASE_BODY(point_markers)
{
    Fixture fx;
    fx.create({{"type", "point"}, {"name", "P"}, {"params", {1, 2}}});
    segment(fx, "L", "A", {0, 0}, "B", {10, 0});
    auto style = [&](const std::string &id) {
        return fx.run("feature.get", {{"id", id}})
            .value("style", json::object());
    };
    const std::string socket = "draftpad/electrical/socket-outlet";
    const std::string valve = "draftpad/plumbing/gate-valve";
    // The libraries, listed; a symbol's source.
    json all = fx.run("symbol.list");
    ATF_REQUIRE(all.size() >= 60);
    ATF_REQUIRE_EQ(fx.run("symbol.list", {{"category", "hvac"}})[0]["library"],
                   "draftpad");
    ATF_REQUIRE(fx.run("symbol.get", {{"key", socket}})["svg"]
                    .get<std::string>()
                    .find("<svg") == 0);
    // Drawn as a symbol; a marker annotation with a leader.
    fx.run("feature.style",
           {{"ids", {"P"}},
            {"style", {{"point", "svg"}, {"marker", socket}, {"size", 20}}}});
    json annotation = {{"symbol", valve},
                       {"offset", {12, -4}},
                       {"unit", "drawing"},
                       {"size", 5},
                       {"leader", true}};
    fx.run("feature.style",
           {{"ids", {"P"}}, {"style", {{"annotation", annotation}}}});
    ATF_REQUIRE_EQ(style("P")["marker"], socket);
    ATF_REQUIRE_EQ(style("P")["annotation"], annotation);
    // The drawing has its copy of each.
    ATF_REQUIRE(fx.session->document().symbols().count(socket));
    ATF_REQUIRE(fx.run("symbol.get", {{"key", valve}})["inDrawing"]);
    // Refused: a marker on a line, an unknown symbol, a symbol point
    // without its marker, a bad offset or unit.
    ATF_REQUIRE_EQ(errorCode(fx, "feature.style",
                             {{"ids", {"L"}},
                              {"style", {{"point", "svg"},
                                         {"marker", socket}}}}),
                   "no-style");
    ATF_REQUIRE_EQ(errorCode(fx, "feature.style",
                             {{"ids", {"P"}},
                              {"style", {{"marker", "draftpad/x/none"}}}}),
                   "unknown-symbol");
    ATF_REQUIRE_EQ(errorCode(fx, "feature.style",
                             {{"ids", {"A"}}, {"style", {{"point", "svg"}}}}),
                   "bad-style");
    for (const json &bad : {json{{"symbol", valve}, {"offset", {1}}},
                            json{{"symbol", valve}, {"unit", "mm"}},
                            json{{"symbol", valve}, {"size", 0}},
                            json{{"offset", {0, 0}}}})
        ATF_REQUIRE_EQ(errorCode(fx, "feature.style",
                                 {{"ids", {"P"}},
                                  {"style", {{"annotation", bad}}}}),
                       "bad-style");
    ATF_REQUIRE_EQ(style("P")["annotation"], annotation);
    // Another point symbol drops the marker; null drops the annotation.
    fx.run("feature.style", {{"ids", {"A"}},
                             {"style", {{"point", "svg"}, {"marker", valve}}}});
    fx.run("feature.style", {{"ids", {"A"}}, {"style", {{"point", "plus"}}}});
    ATF_REQUIRE(!style("A").contains("marker"));
    // A library of one's own.
    std::filesystem::create_directories("lib/fire");
    std::ofstream("lib/fire/extinguisher.svg")
        << "<svg viewBox=\"0 0 10 10\"><title>Extinguisher</title>"
           "<rect x=\"3\" y=\"1\" width=\"4\" height=\"8\"/></svg>";
    std::ofstream("lib/fire/bad.svg") << "<svg viewBox=\"0 0 1 1\">";
    json lib = fx.run("library.add", {{"path", "lib"}, {"name", "Fire"}});
    ATF_REQUIRE_EQ(lib["symbols"], 1);
    ATF_REQUIRE_EQ(lib["refused"][0]["file"], "fire/bad.svg");
    ATF_REQUIRE_EQ(fx.run("library.list").size(), 2u);
    fx.run("feature.style",
           {{"ids", {"B"}},
            {"style",
             {{"point", "svg"}, {"marker", "Fire/fire/extinguisher"}}}});
    // Saved with the symbols in use only; read where the library is
    // gone.
    fx.run("feature.style", {{"ids", {"A"}}, {"style", {{"point", nullptr}}}});
    fx.run("document.save", {{"path", "markers.json"}});
    std::ifstream in("markers.json");
    json file = json::parse(in);
    ATF_REQUIRE_EQ(file["symbols"].size(), 3u); // socket, valve, Fire's
    ATF_REQUIRE(!file["symbols"].contains("x"));
    std::ofstream("markers-copy.json") << file.dump();
    Fixture again; // without the Fire library
    again.run("document.open", {{"path", "markers-copy.json"}});
    ATF_REQUIRE_EQ(again.run("symbol.get",
                             {{"key", "Fire/fire/extinguisher"}})["title"],
                   "Extinguisher");
    // Copied to it, the symbols go along.
    fx.run("edit.copy", {{"ids", {"P"}}});
    again.session->clipboard() = fx.session->clipboard();
    again.run("document.new");
    json p = again.run("edit.paste");
    ATF_REQUIRE_EQ(again.run("feature.get", {{"id", p["created"][0]["id"]}})
                       ["style"]["annotation"]["symbol"],
                   valve);
    ATF_REQUIRE(again.session->document().symbols().count(socket));
    // A file naming a symbol it does not carry is refused.
    file["symbols"].erase(socket);
    std::ofstream("missing.json") << file.dump();
    ATF_REQUIRE_EQ(errorCode(again, "document.open",
                             {{"path", "missing.json"}}),
                   "bad-file");
}

ATF_TEST_CASE_WITHOUT_HEAD(cut_paste_between_tabs);
ATF_TEST_CASE_BODY(cut_paste_between_tabs)
{
    Fixture fx;
    segment(fx, "L", "A", {0, 0}, "B", {10, 0});
    fx.create({{"type", "length"}, {"name", "D"}, {"refs", {"L"}}});
    // Cut is a deletion: what depends on L is resolved first.
    ATF_REQUIRE_EQ(errorCode(fx, "edit.cut", {{"ids", {"L"}}}),
                   "has-dependents");
    json c = fx.run("edit.cut", {{"ids", {"L"}}, {"cascade", true}});
    ATF_REQUIRE_EQ(errorCode(fx, "feature.get", {{"id", "D"}}),
                   "unknown-feature");
    // Pasted in another tab: on its current layer, without D.
    json t = fx.run("tab.create");
    fx.run("edit.paste");
    json l = fx.run("feature.get", {{"id", "L"}});
    ATF_REQUIRE_EQ(l["tab"], t["id"]);
    ATF_REQUIRE_EQ(l["layer"], t["layers"][0]["id"]);
    ATF_REQUIRE_EQ(fx.run("feature.list", {{"type", "length"}}).size(), 0u);
    // A split keeps its parts on the line's layer.
    fx.run("tab.activate", {{"tab", "Default"}});
    json parts = fx.run("geometry.split", {{"id", "L"}, {"at", {{5, 0}}}});
    json p = fx.run("feature.get", {{"id", parts["parts"][0]["id"]}});
    ATF_REQUIRE_EQ(p["layer"], l["layer"]);
}

ATF_TEST_CASE_WITHOUT_HEAD(construction_is_fixed);
ATF_TEST_CASE_BODY(construction_is_fixed)
{
    Fixture fx;
    segment(fx, "C", "A", {0, 0}, "B", {10, 2});
    fx.run("feature.set", {{"id", "C"}, {"construction", true}});
    fx.create({{"type", "point"}, {"name", "P"}, {"params", {3, 5}}});
    fx.create({{"type", "coincident"}, {"refs", {"P", "C"}}});
    // The construction line, and its points, stay; P goes onto it.
    ATF_REQUIRE(near(fx.at("A").x, 0) && near(fx.at("B").y, 2));
    ATF_REQUIRE(near(fx.at("P").y, 0.2 * fx.at("P").x));
    // A constraint on it alone cannot move it: it is in conflict.
    json h = fx.create({{"type", "horizontal"}, {"refs", {"C"}}});
    ATF_REQUIRE(!h["solve"]["converged"]);
    ATF_REQUIRE(near(fx.at("B").y, 2));
    fx.run("edit.undo");
    // The user still moves it.
    fx.run("feature.set", {{"id", "B"}, {"params", {10, 0}}});
    ATF_REQUIRE(near(fx.at("B").y, 0) && near(fx.at("P").y, 0));
}

ATF_TEST_CASE_WITHOUT_HEAD(vertex_and_click_inputs);
ATF_TEST_CASE_BODY(vertex_and_click_inputs)
{
    Fixture fx;
    // Clicks on empty space give anonymous points.
    json l = fx.create({{"type", "line"}, {"name", "L"},
                        {"refs", {{0, 0}, {10, 0}}}});
    json a = fx.run("feature.get", {{"id", l["refs"][0]}});
    ATF_REQUIRE(a["anonymous"] == true);
    // A line drawn from the end of another shares its point.
    json m = fx.create({{"type", "line"}, {"name", "M"},
                        {"refs", {"end(L)", {10, 10}}}});
    ATF_REQUIRE(m["refs"][0] == l["refs"][1]);
    // A point on a curve: anchored there, at the nearest place.
    json on = fx.create({{"type", "line"},
                         {"refs", {json{{"on", "L"}, {"at", {3, 5}}},
                                   {3, -8}}}});
    json onp = fx.run("feature.get", {{"id", on["refs"][0]}});
    ATF_REQUIRE(near(onp["params"][0], 3) && near(onp["params"][1], 0));
    ATF_REQUIRE_EQ(onp["anchors"].size(), 1u);
    // The crossing of two curves is one shared anonymous point.
    guide(fx, "H", "horizontal", 4);
    guide(fx, "V", "vertical", 7);
    json x1 = fx.create({{"type", "line"},
                         {"refs", {"intersect(H,V)", {0, 9}}}});
    json x2 = fx.create({{"type", "line"},
                         {"refs", {json{{"intersect", {"V", "H"}}},
                                   {9, 9}}}});
    ATF_REQUIRE(x1["refs"][0] == x2["refs"][0]);
    ATF_REQUIRE(near(atId(fx, x1["refs"][0]).x, 7) &&
                near(atId(fx, x1["refs"][0]).y, 4));
    // A constraint on a vertex that is no point: an anonymous point kept
    // at the vertex, shared by the constraints on it.
    fx.create({{"type", "circle"}, {"name", "K"},
               {"params", {20, 20, 3}}});
    json c1 = fx.create({{"type", "coincident"}, {"name", "C1"},
                         {"refs", {"M", "center(K)"}}});
    json c2 = fx.create({{"type", "fixed"}, {"name", "F"},
                         {"refs", {"center(K)"}}});
    ATF_REQUIRE(c1["refs"][1] == c2["refs"][0]);
    std::string kc = c1["refs"][1];
    json k = fx.run("feature.get", {{"id", "K"}});
    ATF_REQUIRE(near(k["params"][0], 10)); // the circle went onto M
    ATF_REQUIRE(near(atId(fx, kc).x, 10) &&
                near(atId(fx, kc).y, k["params"][1].get<double>()));
    // Deleting the circle: its center point goes, and what uses it is a
    // dependent of the circle.
    json check = fx.run("feature.deleteCheck", {{"ids", {"K"}}});
    std::set<std::string> conflicting;
    for (const json &c : check["conflicts"])
        conflicting.insert(c["name"].get<std::string>());
    ATF_REQUIRE(conflicting.count("C1") && conflicting.count("F"));
    // Without the constraints, the center point is released.
    fx.run("feature.delete", {{"ids", {"C1", "F"}}});
    ATF_REQUIRE_EQ(errorCode(fx, "feature.get", {{"id", kc}}),
                   "unknown-feature");
}

ATF_TEST_CASE_WITHOUT_HEAD(polyline_segments_and_arcs);
ATF_TEST_CASE_BODY(polyline_segments_and_arcs)
{
    Fixture fx;
    json r = fx.run("geometry.polyline",
                    {{"start", {0, 0}},
                     {"elements",
                      {{{"to", {10, 0}}},
                       {{"to", {20, 10}}, {"arc", true}},
                       {{"to", {10, 20}}, {"arc", true}},
                       {{"to", {0, 20}}}}},
                     {"close", true}});
    ATF_REQUIRE_EQ(r["created"].size(), 5u);
    ATF_REQUIRE_EQ(r["constraints"].size(), 2u); // the two tangents
    std::vector<json> el;
    for (const json &e : r["created"])
        el.push_back(fx.run("feature.get", {{"id", e["id"]}}));
    ATF_REQUIRE_EQ(el[1]["type"], "arc");
    for (std::size_t i = 0; i < el.size(); ++i) // shared end points
        ATF_REQUIRE(el[i]["refs"][1] == el[(i + 1) % el.size()]["refs"][0]);
    ATF_REQUIRE(near(el[1]["params"][0], 10) &&
                near(el[1]["params"][1], 10));
    json st = fx.run("solver.solve");
    ATF_REQUIRE(st["converged"] && st["overConstraints"].empty());
    // The arcs stay tangent when a point moves.
    std::string corner = el[0]["refs"][0];
    fx.run("feature.set", {{"id", corner}, {"params", {0, -5}}});
    json arc = fx.run("feature.get", {{"id", el[1]["id"]}});
    json seg = fx.run("feature.get", {{"id", el[0]["id"]}});
    Vec2 c{arc["params"][0], arc["params"][1]};
    Vec2 p{seg["vertices"]["start"][0], seg["vertices"]["start"][1]};
    Vec2 q{seg["vertices"]["end"][0], seg["vertices"]["end"][1]};
    double dist = std::abs((q - p).cross(c - p)) / (q - p).norm();
    ATF_REQUIRE(near(dist, (q - c).norm()));

    // A first arc goes along the drag direction: here a right turn.
    r = fx.run("geometry.polyline",
               {{"start", {40, 0}},
                {"elements",
                 {{{"to", {40, 10}}, {"arc", true},
                   {"direction", {-1, 0}}}}}});
    json a = fx.run("feature.get", {{"id", r["created"][0]["id"]}});
    ATF_REQUIRE(near(a["vertices"]["middle"][0], 35) &&
                near(a["vertices"]["middle"][1], 5));
    ATF_REQUIRE(r["constraints"].empty());
    ATF_REQUIRE_EQ(errorCode(fx, "geometry.polyline",
                             {{"start", {0, 50}},
                              {"elements",
                               {{{"to", {10, 50}}},
                                {{"to", {20, 50}}, {"arc", true}}}}}),
                   "arc-is-straight");
    // A polyline from the end of a line shares its point.
    segment(fx, "L", "A", {0, 80}, "B", {10, 80});
    r = fx.run("geometry.polyline", {{"start", "end(L)"},
                                     {"elements", {{{"to", {10, 90}}}}}});
    ATF_REQUIRE(fx.run("feature.get",
                       {{"id", r["created"][0]["id"]}})["refs"][0] ==
                fx.run("feature.get", {{"id", "B"}})["id"]);
}

ATF_TEST_CASE_WITHOUT_HEAD(fixed_feature);
ATF_TEST_CASE_BODY(fixed_feature)
{
    Fixture fx;
    // A fixed line keeps its start and direction; its length is free.
    segment(fx, "L", "A", {1, 1}, "B", {4, 5});
    fx.create({{"type", "fixed"}, {"refs", {"L"}}});
    json len = fx.create({{"type", "length"}, {"refs", {"L"}},
                          {"props", {{"value", 10}}}});
    ATF_REQUIRE(len["solve"]["converged"]);
    ATF_REQUIRE(near(fx.at("A").x, 1) && near(fx.at("A").y, 1));
    ATF_REQUIRE(near(fx.at("B").x, 7) && near(fx.at("B").y, 9));
    ATF_REQUIRE_EQ(fx.state("L"), "full");
    // A fixed circle keeps its center; its radius is free.
    fx.create({{"type", "circle"}, {"name", "K"}, {"params", {0, 0, 2}}});
    fx.create({{"type", "fixed"}, {"refs", {"K"}},
               {"props", {{"x", "2 cm"}, {"y", 0}}}});
    json k = fx.run("feature.get", {{"id", "K"}});
    ATF_REQUIRE(near(k["params"][0], 20)); // units converted
    fx.create({{"type", "point"}, {"name", "P"}, {"params", {20, 7}}});
    fx.create({{"type", "fixed"}, {"refs", {"P"}}});
    fx.create({{"type", "coincident"}, {"refs", {"P", "K"}}});
    k = fx.run("feature.get", {{"id", "K"}});
    ATF_REQUIRE(near(k["params"][0], 20) && near(k["params"][2], 7));
    // A fixed arc keeps its center and start; its sweep is free.
    fx.create({{"type", "arc"}, {"name", "R"},
               {"params", {50, 0, 5, 0, 90}}});
    fx.create({{"type", "fixed"}, {"refs", {"R"}}});
    fx.run("feature.set", {{"id", "R"}, {"params", {50, 0, 5, 0, 120}}});
    json r = fx.run("feature.get", {{"id", "R"}});
    ATF_REQUIRE(near(r["params"][4], 120));
    fx.run("feature.set", {{"id", "R"}, {"params", {60, 0, 5, 30, 120}}});
    r = fx.run("feature.get", {{"id", "R"}});
    ATF_REQUIRE(near(r["params"][0], 50) && near(r["params"][3], 0));
    ATF_REQUIRE_EQ(errorCode(fx, "feature.create",
                             {{"type", "fixed"}, {"refs", {"L"}},
                              {"props", {{"axes", "x"}}}}),
                   "bad-feature");
}

namespace {

std::set<std::string> conflictNames(Fixture &fx, const char *cmd,
                                    const json &p)
{
    std::set<std::string> v;
    try {
        fx.run(cmd, p);
    } catch (const Error &e) {
        if (e.code() == "has-dependents")
            for (const json &c : e.data())
                v.insert(c["name"].get<std::string>());
    }
    return v;
}

} // namespace

// uc-delete-reassign and uc-delete-cascade.
ATF_TEST_CASE_WITHOUT_HEAD(delete_reassign_and_cascade);
ATF_TEST_CASE_BODY(delete_reassign_and_cascade)
{
    Fixture fx;
    segment(fx, "L", "A", {0, 0}, "B", {10, 0});
    fx.create({{"type", "point"}, {"name", "C"}, {"params", {10, 10}}});
    fx.create({{"type", "line"}, {"name", "M"}, {"refs", {"B", "C"}}});
    fx.create({{"type", "length"}, {"name", "Len"}, {"refs", {"M"}}});
    std::size_t before = fx.run("feature.list").size();
    // Unresolved: postponed, with the dependents to resolve.
    ATF_REQUIRE((conflictNames(fx, "feature.delete", {{"ids", {"B"}}}) ==
                 std::set<std::string>{"L", "M"}));
    // Deleting M brings its own dependent in: all must be resolved, or
    // nothing happens.
    json p = {{"ids", {"B"}},
              {"resolve", {{"L", {{"replace", {{"B", {5, 5}}}}}},
                           {"M", {{"delete", true}}}}}};
    ATF_REQUIRE((conflictNames(fx, "feature.delete", p) ==
                 std::set<std::string>{"Len"}));
    ATF_REQUIRE_EQ(fx.run("feature.list").size(), before);
    ATF_REQUIRE(near(fx.at("B").x, 10));
    p["resolve"]["Len"] = {{"delete", true}};
    json r = fx.run("feature.delete", p);
    ATF_REQUIRE_EQ(r["reassigned"].size(), 1u);
    json l = fx.run("feature.get", {{"id", "L"}});
    ATF_REQUIRE(near(l["vertices"]["end"][0], 5) &&
                near(l["vertices"]["end"][1], 5));
    ATF_REQUIRE_EQ(errorCode(fx, "feature.get", {{"id", "M"}}),
                   "unknown-feature");
    // One step to undo.
    fx.run("edit.undo");
    ATF_REQUIRE_EQ(fx.run("feature.list").size(), before);
    ATF_REQUIRE(near(fx.run("feature.get",
                            {{"id", "L"}})["vertices"]["end"][0],
                     10));
    // Full new inputs work too.
    fx.run("feature.delete",
           {{"ids", {"C"}},
            {"resolve", {{"M", {{"refs", {"B", {20, 0}}}}}}}});
    ATF_REQUIRE(near(fx.run("feature.get",
                            {{"id", "M"}})["vertices"]["end"][0],
                     20));
    // Cascade: everything that depends on it goes.
    r = fx.run("feature.delete", {{"ids", {"B"}}, {"cascade", true}});
    for (const char *gone : {"B", "L", "M", "Len"})
        ATF_REQUIRE_EQ(errorCode(fx, "feature.get", {{"id", gone}}),
                       "unknown-feature");
    ATF_REQUIRE(fx.at("A").x == 0); // what it depended on stays
}

// uc-delete-cutter: the parts depend on the cutter through the cut.
ATF_TEST_CASE_WITHOUT_HEAD(delete_cutter_reassign);
ATF_TEST_CASE_BODY(delete_cutter_reassign)
{
    Fixture fx;
    segment(fx, "L", "A", {0, 0}, "B", {10, 0});
    segment(fx, "C", "C1", {4, -5}, "C2", {4, 5});
    fx.run("geometry.cut", {{"id", "L"}, {"cutter", "C"}});
    ATF_REQUIRE((conflictNames(fx, "feature.delete", {{"ids", {"C"}}}) ==
                 std::set<std::string>{"L.1", "L.2"}));
    fx.run("feature.delete",
           {{"ids", {"C"}},
            {"resolve", {{"L.1", {{"refs", {"A", {4, 0}}}}},
                         {"L.2", {{"delete", true}}}}}});
    json part = fx.run("feature.get", {{"id", "L.1"}});
    ATF_REQUIRE(!part["props"].contains("operation"));
    ATF_REQUIRE_EQ(part["refs"].size(), 2u);
    ATF_REQUIRE(near(part["vertices"]["end"][0], 4));
    ATF_REQUIRE_EQ(errorCode(fx, "feature.get", {{"id", "L.2"}}),
                   "unknown-feature");
}

// @impl 0f87-6b19-dcd4-65f7
// Drag: a moved line keeps its anonymous points anonymous; a moved
// point takes its line along; a fixed point does not move.
ATF_TEST_CASE_WITHOUT_HEAD(move_features);
ATF_TEST_CASE_BODY(move_features)
{
    Fixture fx;
    json l = fx.create({{"type", "line"}, {"name", "L"},
                        {"refs", {{0, 0}, {10, 0}}}});
    json r = fx.run("feature.move", {{"ids", {"L"}}, {"by", {5, 2}}});
    ATF_REQUIRE_EQ(r["moved"].size(), 3u);
    json a = fx.run("feature.get", {{"id", l["refs"][0]}});
    ATF_REQUIRE(a["anonymous"]);
    ATF_REQUIRE(near(a["params"][0], 5) && near(a["params"][1], 2));
    // A named end, moved: the line follows it.
    fx.create({{"type", "point"}, {"name", "P"}, {"params", {30, 0}}});
    json m = fx.create({{"type", "line"}, {"name", "M"},
                        {"refs", {"P", {40, 0}}}});
    fx.run("feature.move", {{"ids", {"P"}}, {"by", {0, 3}}});
    json v = fx.run("feature.get", {{"id", "M"}})["vertices"];
    ATF_REQUIRE(near(v["start"][1], 3) && near(v["end"][1], 0));
    // One step: undo puts the line back, redo moves it again.
    fx.run("edit.undo");
    v = fx.run("feature.get", {{"id", "M"}})["vertices"];
    ATF_REQUIRE(near(v["start"][1], 0));
    fx.run("edit.redo");
    // Fixed where it is: the move gives way.
    fx.create({{"type", "fixed"}, {"refs", {"P"}}});
    fx.run("feature.move", {{"ids", {"P"}}, {"by", {4, 0}}});
    json pp = fx.run("feature.get", {{"id", "P"}});
    ATF_REQUIRE(near(pp["params"][0], 30) && near(pp["params"][1], 3));
}

// @impl 0f87-6b19-b5f8-96a5
ATF_TEST_CASE_WITHOUT_HEAD(tools_listed);
ATF_TEST_CASE_BODY(tools_listed)
{
    Fixture fx;
    json tools = fx.run("tools.list");
    int constraints = 0, annotations = 0;
    for (const json &t : tools) {
        constraints += t["group"] == "constraint";
        annotations += t["group"] == "annotation";
    }
    ATF_REQUIRE_EQ(constraints, 15);
    // x-y, length, distance, angle, text
    ATF_REQUIRE_EQ(annotations, 5);
    // A form makes what it says: the x-y annotation is a fixed point
    // that does not constrain.
    fx.create({{"type", "point"}, {"name", "P"}, {"params", {1, 2}}});
    for (const json &t : tools)
        if (t["name"] == "xy") {
            json f = t["forms"][0];
            json made = fx.create({{"type", f["type"]},
                                   {"refs", {"P"}},
                                   {"props", f["props"]}});
            ATF_REQUIRE_EQ(made["role"], "annotation");
        }
}

// uc-candidate-selection: at a click, the candidate with the fewest
// degrees of freedom is taken.
// @impl 0f87-6b1a-81cd-394b
ATF_TEST_CASE_WITHOUT_HEAD(geometry_before_guide);
ATF_TEST_CASE_BODY(geometry_before_guide)
{
    // A line snapped on a guide, cut by a crossing line: under the
    // mouse, its parts come before the guide.
    Fixture fx;
    guide(fx, "G", "horizontal", 0);
    fx.create({{"type", "line"}, {"name", "L"},
               {"refs", {json{{"on", "G"}, {"at", {-10, 0}}},
                         json{{"on", "G"}, {"at", {14, 0}}}}}});
    segment(fx, "C", "C1", {4, -5}, "C2", {4, 5});
    fx.run("geometry.cut", {{"id", "L"}, {"cutter", "C"}});
    std::string part = fx.run("feature.get", {{"id", "L.1"}})["id"];
    json r = fx.run("input.candidates",
                    {{"at", {-2, 0.1}}, {"tolerance", 0.5}});
    ATF_REQUIRE(r["features"].size() >= 2u);
    ATF_REQUIRE_EQ(r["features"][0]["id"], part);
    ATF_REQUIRE_EQ(r["candidates"][0]["kind"], "on");
    ATF_REQUIRE_EQ(r["candidates"][0]["anchors"][0], part);
    // Of two lines at the same place, the newer comes first.
    segment(fx, "P", "P1", {20, 0}, "P2", {30, 0});
    std::string older = fx.run("feature.get", {{"id", "P"}})["id"];
    json q = fx.create({{"type", "line"}, {"name", "Q"},
                        {"refs", {"P1", "P2"}}});
    r = fx.run("input.candidates", {{"at", {25, 0.1}}, {"tolerance", 0.5}});
    ATF_REQUIRE_EQ(r["features"][0]["id"], q["id"]);
    ATF_REQUIRE_EQ(r["features"][1]["id"], older);
    // A point before a curve, even a little further from the mouse.
    r = fx.run("input.candidates", {{"at", {20.3, 0.05}}, {"tolerance", 0.5}});
    std::string p1 = fx.run("feature.get", {{"id", "P1"}})["id"];
    ATF_REQUIRE_EQ(r["features"][0]["id"], p1);
}

ATF_TEST_CASE_WITHOUT_HEAD(input_candidates);
ATF_TEST_CASE_BODY(input_candidates)
{
    Fixture fx;
    // Their middles are off the crossing.
    segment(fx, "H", "H1", {-10, 0}, "H2", {14, 0});
    segment(fx, "V", "V1", {0, -10}, "V2", {0, 6});
    auto at = [&](double x, double y) {
        return fx.run("input.candidates",
                      {{"at", {x, y}}, {"tolerance", 0.5}});
    };
    json r = at(0.2, 0.1);
    ATF_REQUIRE_EQ(r["candidates"][0]["kind"], "intersection");
    ATF_REQUIRE_EQ(r["candidates"][0]["dof"], 0);
    ATF_REQUIRE(near(r["candidates"][0]["at"][0], 0));
    ATF_REQUIRE_EQ(r["features"].size(), 2u);
    ATF_REQUIRE_EQ(r["candidates"].back()["kind"], "free");
    // A line from the crossing: the next click there finds its point.
    json l = fx.create({{"type", "line"},
                        {"refs", {r["candidates"][0]["input"], {5, 5}}}});
    r = at(0.1, -0.2);
    ATF_REQUIRE_EQ(r["candidates"][0]["kind"], "point");
    ATF_REQUIRE(r["candidates"][0]["input"] == l["refs"][0]);
    // On a line, away from anything else: a point on it, 1 dof.
    r = at(8, 0.3);
    ATF_REQUIRE_EQ(r["candidates"][0]["kind"], "on");
    ATF_REQUIRE_EQ(r["candidates"][0]["dof"], 1);
    ATF_REQUIRE(near(r["candidates"][0]["at"][1], 0));
    ATF_REQUIRE(r["features"][0]["id"] ==
                fx.run("feature.get", {{"id", "H"}})["id"]);
    // Nothing there: free.
    r = at(30, 30);
    ATF_REQUIRE_EQ(r["candidates"].size(), 1u);
    ATF_REQUIRE(r["features"].empty());
    // An arc counts only along its sweep; its center is a vertex.
    fx.create({{"type", "arc"}, {"name", "A"},
               {"params", {50, 0, 10, 0, 90}}});
    ATF_REQUIRE_EQ(at(50, -10)["candidates"].size(), 1u);
    ATF_REQUIRE_EQ(at(50, 10.2)["candidates"][0]["kind"], "vertex");
    ATF_REQUIRE_EQ(at(50.1, 0)["candidates"][0]["kind"], "vertex");
    const double sixth = std::numbers::pi / 6;
    json c = at(50 + 10 * std::cos(sixth), 10 * std::sin(sixth) + 0.2);
    ATF_REQUIRE_EQ(c["candidates"][0]["kind"], "on");
    // A named point anchored where the candidate says stays on the arc.
    json p = fx.create({{"type", "point"},
                        {"params", c["candidates"][0]["at"]},
                        {"anchors", c["candidates"][0]["anchors"]}});
    fx.run("feature.set", {{"id", "A"}, {"params", {{"r", 12}}}});
    json pp = fx.run("feature.get", {{"id", p["id"]}});
    Vec2 q{pp["params"][0].get<double>() - 50, pp["params"][1]};
    ATF_REQUIRE(near(q.norm(), 12));
    // The second point of an infinite line is no extremity.
    fx.create({{"type", "line"}, {"name", "I"},
               {"refs", {{100, 0}, {110, 0}}},
               {"props", {{"infinite", true}}}});
    ATF_REQUIRE_EQ(at(110, 0.1)["candidates"][0]["kind"], "on");
    ATF_REQUIRE_EQ(at(100, 0.1)["candidates"][0]["kind"], "point");
}

// macro-replays-unnamed-refs: what a macro made, it refers to through
// results, so it replays on another drawing.
ATF_TEST_CASE_WITHOUT_HEAD(macro_unnamed_features);
ATF_TEST_CASE_BODY(macro_unnamed_features)
{
    Fixture fx;
    fx.run("macro.start");
    json l = fx.create({{"type", "line"}, {"refs", {{0, 0}, {10, 0}}}});
    std::string a = l["refs"][0], b = l["refs"][1]; // anonymous points
    fx.create({{"type", "line"}, {"refs", {b, {10, 10}}}});
    json parts = fx.run("geometry.split",
                        {{"id", l["id"]}, {"at", {{4, 0}}}});
    std::string cutPoint = fx.run(
        "feature.get", {{"id", parts["parts"][0]["id"]}})["refs"][2];
    fx.create({{"type", "fixed"}, {"refs", {cutPoint}}});
    fx.run("feature.set", {{"id", a}, {"params", {-5, 0}}});
    std::string macro = fx.run("macro.stop")["script"];
    ATF_REQUIRE(macro.find(a) == std::string::npos); // no raw ids
    ATF_REQUIRE(macro.find(cutPoint) == std::string::npos);

    // Replayed on a drawing that already has other features.
    Fixture other;
    segment(other, "X", "X1", {50, 50}, "X2", {60, 60});
    json r = other.run("script.run", {{"code", macro}});
    ATF_REQUIRE(r.contains("output"));
    json lines = other.run("feature.list", {{"type", "line"}});
    ATF_REQUIRE_EQ(lines.size(), 5u); // X, the second line, two parts
    bool fixedFound = false;
    for (const json &f : other.run("feature.list", {{"type", "fixed"}})) {
        json p = other.run("feature.get", {{"id", f["refs"][0]}});
        fixedFound = near(p["params"][0], 4) && near(p["params"][1], 0);
    }
    ATF_REQUIRE(fixedFound);
}

// The use case uc-split-distance-vertical, scripted through the API.
ATF_TEST_CASE_WITHOUT_HEAD(uc_split_distance_vertical);
ATF_TEST_CASE_BODY(uc_split_distance_vertical)
{
    Fixture fx;
    // 1. One horizontal guide, two vertical ones.
    guide(fx, "H1", "horizontal", 0);
    guide(fx, "V1", "vertical", 0);
    guide(fx, "V2", "vertical", 90);
    // 2. A line between the two crossings.
    std::string i1 = crossing(fx, "H1", "V1");
    std::string i2 = crossing(fx, "H1", "V2");
    fx.create({{"type", "line"}, {"name", "Line1"}, {"refs", {i1, i2}}});
    // 3. A second horizontal guide.
    guide(fx, "H2", "horizontal", 40);
    // 4. Split at two clicked locations: points 1 to 4.
    json parts = fx.run("geometry.split",
                        {{"id", "Line1"}, {"at", {{30, 0}, {60, 0}}}});
    ATF_REQUIRE_EQ(parts["parts"].size(), 3u);
    json s1 = fx.run("feature.get", {{"id", "Line1.1"}});
    json s3 = fx.run("feature.get", {{"id", "Line1.3"}});
    std::string p1 = s1["refs"][1], p2 = s1["refs"][2];
    std::string p3 = s3["refs"][1], p4 = s3["refs"][2];
    // 5. Distances 1-2, 2-3, 3-4 (constraints, with leaders).
    for (auto [a, b] : {std::pair{p1, p2}, {p2, p3}, {p3, p4}})
        fx.create({{"type", "distance"}, {"refs", {a, b}},
                   {"props", {{"leader", {0, -10}}}}});
    // 7. Delete the middle segment: points 2 and 3 remain.
    fx.run("feature.delete", {{"ids", {"Line1.2"}}});
    fx.run("feature.get", {{"id", p2}});
    fx.run("feature.get", {{"id", p3}});
    // 8. The upper segment, ends anchored on the second guide.
    json u1 = fx.create({{"type", "point"}, {"anonymous", true},
                         {"params", {25, 41}}, {"anchors", {"H2"}}});
    json u2 = fx.create({{"type", "point"}, {"anonymous", true},
                         {"params", {70, 39}}, {"anchors", {"H2"}}});
    fx.create({{"type", "line"}, {"name", "Upper"},
               {"refs", {u1["id"], u2["id"]}}});
    // 9, 10. The connecting segments.
    fx.create({{"type", "line"}, {"name", "Left"},
               {"refs", {p2, u1["id"]}}});
    fx.create({{"type", "line"}, {"name", "Right"},
               {"refs", {p3, u2["id"]}}});
    Vec2 before2 = atId(fx, p2), before3 = atId(fx, p3);
    // 11. Vertical on the two connecting segments.
    fx.create({{"type", "vertical"}, {"refs", {"Left"}}});
    json last = fx.create({{"type", "vertical"}, {"refs", {"Right"}}});
    ATF_REQUIRE(last["solve"]["converged"]);
    // Expected: the upper segment moved along the second guide.
    Vec2 a = atId(fx, u1["id"]), b = atId(fx, u2["id"]);
    ATF_REQUIRE(near(a.y, 40) && near(b.y, 40));
    ATF_REQUIRE(near(a.x, atId(fx, p2).x) && near(b.x, atId(fx, p3).x));
    ATF_REQUIRE(near(atId(fx, p2).x, before2.x) &&
                near(atId(fx, p3).x, before3.x));
}

ATF_TEST_CASE_WITHOUT_HEAD(collinear_lines);
ATF_TEST_CASE_BODY(collinear_lines)
{
    // Apart: both ends of the second go on the line through the first.
    Fixture fx;
    segment(fx, "L", "A", {0, 0}, "B", {10, 0});
    segment(fx, "M", "C", {12, 1}, "D", {20, 3});
    fx.create({{"type", "fixed"}, {"refs", {"A"}},
               {"props", {{"x", 0}, {"y", 0}}}});
    fx.create({{"type", "fixed"}, {"refs", {"B"}},
               {"props", {{"x", 10}, {"y", 0}}}});
    json r = fx.create({{"type", "collinear"}, {"refs", {"L", "M"}}});
    ATF_REQUIRE(r["solve"]["converged"]);
    ATF_REQUIRE_EQ(r["solve"]["dof"], 2);
    ATF_REQUIRE(near(fx.at("C").y, 0) && near(fx.at("D").y, 0));

    // Sharing an end point: one equation, not over-constrained.
    Fixture g;
    segment(g, "L", "A", {0, 0}, "B", {10, 0});
    g.create({{"type", "point"}, {"name", "C"}, {"params", {18, 4}}});
    g.create({{"type", "line"}, {"name", "M"}, {"refs", {"B", "C"}}});
    g.create({{"type", "fixed"}, {"refs", {"A"}},
              {"props", {{"x", 0}, {"y", 0}}}});
    g.create({{"type", "fixed"}, {"refs", {"B"}},
              {"props", {{"x", 10}, {"y", 0}}}});
    r = g.create({{"type", "collinear"}, {"refs", {"L", "M"}}});
    ATF_REQUIRE(r["solve"]["converged"]);
    ATF_REQUIRE(r["state"] != "over");
    ATF_REQUIRE_EQ(r["solve"]["dof"], 1);
    ATF_REQUIRE(near(g.at("C").y, 0) && g.at("C").x > 10);

    // Not a line: refused.
    g.create({{"type", "point"}, {"name", "P"}, {"params", {3, 3}}});
    ATF_REQUIRE(errorCode(g, "feature.create",
                          {{"type", "collinear"}, {"refs", {"L", "P"}}}) !=
                "none");
}

/// The distance from a named point to the line through two others.
static double offLine(Fixture &fx, const char *p, const char *a, const char *b)
{
    Vec2 u = fx.at(b) - fx.at(a);
    return u.cross(fx.at(p) - fx.at(a)) / u.norm();
}

ATF_TEST_CASE_WITHOUT_HEAD(distance_between_lines);
ATF_TEST_CASE_BODY(distance_between_lines)
{
    // Parallel and free: a new value moves one, still parallel.
    {
        Fixture fx;
        segment(fx, "L", "A", {0, 0}, "B", {40, 10});
        segment(fx, "M", "C", {0, 20}, "D", {60, 35});
        json r = fx.create({{"type", "distance"}, {"name", "X"},
                            {"refs", {"L", "M"}}});
        ATF_REQUIRE_EQ(r["state"], "under");
        ATF_REQUIRE_EQ(r["solve"]["dof"], 6);
        r = fx.run("feature.set", {{"id", "X"}, {"props", {{"value", 30}}}});
        ATF_REQUIRE(near(std::abs(offLine(fx, "C", "A", "B")), 30));
        ATF_REQUIRE(near(std::abs(offLine(fx, "D", "A", "B")), 30));
        // To zero: on one line.
        fx.run("feature.set", {{"id", "X"}, {"props", {{"value", 0}}}});
        ATF_REQUIRE(near(offLine(fx, "C", "A", "B"), 0));
        ATF_REQUIRE(near(offLine(fx, "D", "A", "B"), 0));
        ATF_REQUIRE_EQ(fx.run("feature.get", {{"id", "X"}})["state"],
                       "under");
        ATF_REQUIRE((fx.at("D") - fx.at("C")).norm() < 100);
    }
    // Whatever the values, the lines stay near where they were: no end
    // is sent far away to look parallel.
    {
        Fixture fx;
        segment(fx, "L", "A", {0, 0}, "B", {40, 10});
        segment(fx, "M", "C", {0, 20}, "D", {60, 35});
        fx.create({{"type", "distance"}, {"name", "X"},
                   {"refs", {"L", "M"}}});
        for (double value : {30.0, 0.0, 5.0, 0.0, 50.0, 1.0, 0.25, 80.0}) {
            json r = fx.run("feature.set",
                            {{"id", "X"}, {"props", {{"value", value}}}});
            ATF_REQUIRE(r["solve"]["converged"]);
            ATF_REQUIRE(near(std::abs(offLine(fx, "C", "A", "B")), value));
            ATF_REQUIRE(near(std::abs(offLine(fx, "D", "A", "B")), value));
            for (const char *p : {"A", "B", "C", "D"})
                ATF_REQUIRE(fx.at(p).norm() < 300);
        }
    }
    // A point and a line: to zero, and away from it again.
    {
        Fixture fx;
        segment(fx, "L", "A", {0, 0}, "B", {40, 0});
        fx.create({{"type", "point"}, {"name", "P"}, {"params", {10, -7}}});
        fx.create({{"type", "distance"}, {"name", "X"},
                   {"refs", {"P", "L"}}});
        for (double value : {12.0, 0.0, 5.0, 0.0}) {
            json r = fx.run("feature.set",
                            {{"id", "X"}, {"props", {{"value", value}}}});
            ATF_REQUIRE(r["solve"]["converged"]);
            ATF_REQUIRE(near(std::abs(offLine(fx, "P", "A", "B")), value));
            ATF_REQUIRE_EQ(r["solve"]["dof"], 5);
            if (value == 12) // it stays on its side
                ATF_REQUIRE(offLine(fx, "P", "A", "B") < 0);
        }
    }
    // Already parallel by other constraints: not over-constrained, and
    // a parallel added afterwards is not either; another distance is.
    {
        Fixture fx;
        segment(fx, "L", "A", {0, 0}, "B", {40, 0});
        segment(fx, "M", "C", {0, 20}, "D", {40, 20});
        fx.create({{"type", "horizontal"}, {"refs", {"L"}}});
        fx.create({{"type", "horizontal"}, {"refs", {"M"}}});
        json r = fx.create({{"type", "distance"}, {"name", "X"},
                            {"refs", {"L", "M"}}});
        ATF_REQUIRE_EQ(r["state"], "under");
        ATF_REQUIRE_EQ(r["solve"]["dof"], 5);
        ATF_REQUIRE(r["solve"]["overConstraints"].empty());
        fx.run("feature.set", {{"id", "X"}, {"props", {{"value", 35}}}});
        ATF_REQUIRE(near(std::abs(fx.at("C").y - fx.at("A").y), 35));
        ATF_REQUIRE(near(fx.at("C").y, fx.at("D").y));
        r = fx.create({{"type", "distance"}, {"refs", {"L", "M"}}});
        ATF_REQUIRE_EQ(r["state"], "over");
    }
    // Crossing: zero, which constrains nothing; a value makes them
    // parallel, that far apart.
    {
        Fixture fx;
        segment(fx, "L", "A", {0, 0}, "B", {40, 0});
        segment(fx, "M", "C", {10, -10}, "D", {20, 15});
        json r = fx.create({{"type", "distance"}, {"name", "X"},
                            {"refs", {"L", "M"}}});
        ATF_REQUIRE_EQ(r["measure"], 0);
        ATF_REQUIRE_EQ(r["solve"]["dof"], 8);
        ATF_REQUIRE(near(fx.at("C").x, 10) && near(fx.at("D").y, 15));
        r = fx.run("feature.set", {{"id", "X"}, {"props", {{"value", 12}}}});
        ATF_REQUIRE(near(std::abs(offLine(fx, "C", "A", "B")), 12));
        ATF_REQUIRE(near(offLine(fx, "C", "A", "B"),
                         offLine(fx, "D", "A", "B")));
    }
    // An axis is a line; as an annotation it only shows.
    {
        Fixture fx;
        segment(fx, "M", "C", {0, 20}, "D", {40, 20});
        json axis = {{"frame", "x-axis"}};
        json r = fx.create({{"type", "distance"},
                            {"refs", json::array({axis, "M"})},
                            {"props", {{"constraint", false}}}});
        ATF_REQUIRE_EQ(r["role"], "annotation");
        ATF_REQUIRE(near(r["measure"], 20));
        ATF_REQUIRE_EQ(r["solve"]["dof"], 4);
    }
}

ATF_TEST_CASE_WITHOUT_HEAD(dimension_values);
ATF_TEST_CASE_BODY(dimension_values)
{
    auto refused = [](Fixture &fx, const json &p) {
        try {
            fx.run("feature.set", p);
        } catch (const Error &e) {
            return std::pair<std::string, json>{e.code(), e.data()};
        }
        return std::pair<std::string, json>{};
    };
    // An annotation: not given a value, and none is kept from before.
    {
        Fixture fx;
        segment(fx, "L", "A", {0, 0}, "B", {40, 0});
        fx.create({{"type", "length"}, {"name", "N"}, {"refs", {"L"}},
                   {"props", {{"constraint", false}}}});
        ATF_REQUIRE_EQ(refused(fx, {{"id", "N"},
                                    {"props", {{"value", 50}}}})
                           .first,
                       "measured-value");
        fx.run("feature.set", {{"id", "B"}, {"params", {55, 0}}});
        json r = fx.run("feature.set",
                        {{"id", "N"}, {"props", {{"constraint", true}}}});
        ATF_REQUIRE(near(r["props"]["value"], 55));
        ATF_REQUIRE(near(fx.at("B").x, 55));
        // Both at once: a constraint of that value.
        fx.run("feature.set",
               {{"id", "N"}, {"props", {{"constraint", false}}}});
        r = fx.run("feature.set",
                   {{"id", "N"},
                    {"props", {{"constraint", true}, {"value", 30}}}});
        ATF_REQUIRE(near(r["measure"], 30));
    }
    // A chain: the total is blocked by either part, not by what is
    // elsewhere; refused, nothing changes, and the rest still solves.
    {
        Fixture fx;
        segment(fx, "L", "A", {0, 0}, "B", {10, 0});
        fx.create({{"type", "point"}, {"name", "C"}, {"params", {30, 0}}});
        segment(fx, "M", "D", {0, 50}, "E", {20, 50});
        for (const char *p : {"B", "C"})
            fx.create({{"type", "dy"}, {"refs", {"A", p}}});
        fx.create({{"type", "dx"}, {"name", "X1"}, {"refs", {"A", "B"}}});
        fx.create({{"type", "dx"}, {"name", "X2"}, {"refs", {"B", "C"}}});
        fx.create({{"type", "dx"}, {"name", "All"}, {"refs", {"A", "C"}}});
        fx.create({{"type", "length"}, {"name", "Far"}, {"refs", {"M"}}});
        json total = {{"id", "All"}, {"props", {{"value", 33}}}};
        json strict = total;
        strict["strict"] = true;
        auto [code, data] = refused(fx, strict);
        ATF_REQUIRE_EQ(code, "value-blocked");
        json expected = json::array();
        for (const char *x : {"X1", "X2"})
            expected.push_back(fx.run("feature.get", {{"id", x}})["id"]);
        ATF_REQUIRE_EQ(data["conflicts"], expected);
        json r = fx.run("feature.get", {{"id", "All"}});
        ATF_REQUIRE(near(r["props"]["value"], 30));
        r = fx.run("feature.set", {{"id", "Far"}, {"strict", true},
                                   {"props", {{"value", 25}}}});
        ATF_REQUIRE(near(r["measure"], 25));
        // Kept unsatisfied without strict; then it is what stops others.
        r = fx.run("feature.set", total);
        ATF_REQUIRE(!r["solve"]["converged"]);
        data = refused(fx, {{"id", "Far"}, {"strict", true},
                            {"props", {{"value", 22}}}})
                   .second;
        ATF_REQUIRE_EQ(data["conflicts"],
                       json::array({fx.run("feature.get",
                                           {{"id", "All"}})["id"]}));
    }
    // Out of reach: a side longer than the two others together.
    {
        Fixture fx;
        segment(fx, "L", "A", {0, 0}, "B", {30, 0});
        fx.create({{"type", "point"}, {"name", "C"}, {"params", {15, 20}}});
        fx.create({{"type", "distance"}, {"refs", {"A", "C"}}});
        fx.create({{"type", "distance"}, {"refs", {"B", "C"}}});
        fx.create({{"type", "length"}, {"name", "N"}, {"refs", {"L"}}});
        auto [code, data] = refused(fx, {{"id", "N"}, {"strict", true},
                                         {"props", {{"value", 90}}}});
        ATF_REQUIRE_EQ(code, "value-blocked");
        ATF_REQUIRE_EQ(data["conflicts"].size(), 2);
    }
}

namespace {

/// The faces of a wall: left, then right.
std::pair<json, json> facesOf(Fixture &fx, const std::string &wall)
{
    const json w = fx.run("feature.get", {{"id", wall}});
    json left, right;
    for (const json &f : fx.run("feature.list", {{"type", "face"}}))
        if (f["refs"][0] == w["id"])
            (f["props"]["side"] == "left" ? left : right) = f;
    return {left, right};
}

bool at(const json &feature, const char *vertex, double x, double y)
{
    const json &v = feature["vertices"][vertex];
    return near(v[0], x) && near(v[1], y);
}

} // namespace

ATF_TEST_CASE_WITHOUT_HEAD(walls_corners);
ATF_TEST_CASE_BODY(walls_corners)
{
    // Two walls of different widths at a right angle: mitred.
    Fixture fx;
    segment(fx, "L", "A", {0, 0}, "B", {100, 0});
    fx.create({{"type", "point"}, {"name", "C"}, {"params", {100, 80}}});
    fx.create({{"type", "line"}, {"name", "M"}, {"refs", {"B", "C"}}});
    json made = fx.run("geometry.wall", {{"ids", {"L"}}, {"width", 20}});
    ATF_REQUIRE_EQ(made["walls"].size(), 1);
    ATF_REQUIRE_EQ(made["walls"][0]["name"], "Wall1");
    auto [l, r] = facesOf(fx, "Wall1"); // alone: square ends
    ATF_REQUIRE(at(l, "start", 0, 10) && at(l, "end", 100, 10));
    ATF_REQUIRE(at(r, "start", 0, -10) && at(r, "end", 100, -10));
    fx.run("geometry.wall", {{"ids", {"M"}}, {"width", "1 cm"}});
    std::tie(l, r) = facesOf(fx, "Wall1");
    ATF_REQUIRE(at(l, "end", 95, 10) && at(r, "end", 105, -10));
    std::tie(l, r) = facesOf(fx, "Wall2");
    ATF_REQUIRE(at(l, "start", 95, 10) && at(r, "start", 105, -10));
    ATF_REQUIRE(at(l, "end", 95, 80) && at(r, "end", 105, 80));
    // The line stays, still an ordinary one to the solver.
    const json line = fx.run("feature.get", {{"id", "L"}});
    ATF_REQUIRE(line.value("active", true));
    ATF_REQUIRE(!line.value("construction", false));
    // Again, it is changed, not added; by a face of it too.
    fx.run("geometry.wall",
           {{"ids", {l["id"]}}, {"width", 30}, {"side", "left"}});
    ATF_REQUIRE_EQ(fx.run("feature.list", {{"type", "wall"}}).size(), 2);
    std::tie(l, r) = facesOf(fx, "Wall2");
    ATF_REQUIRE(at(l, "end", 70, 80) && at(r, "end", 100, 80));
    // Refused: no line, no width, no such side.
    ATF_REQUIRE_EQ(errorCode(fx, "geometry.wall", {{"ids", {"A"}}}),
                   "bad-feature");
    ATF_REQUIRE_EQ(errorCode(fx, "geometry.wall",
                             {{"ids", {"L"}}, {"width", 0}}),
                   "bad-feature");
    ATF_REQUIRE_EQ(errorCode(fx, "geometry.wall",
                             {{"ids", {"L"}}, {"side", "top"}}),
                   "bad-feature");
    // The default width: 200 mm, whatever the unit.
    Fixture metres;
    metres.run("document.new", {{"unit", "m"}});
    segment(metres, "L", "A", {0, 0}, "B", {10, 0});
    metres.run("geometry.wall", {{"ids", {"L"}}});
    ATF_REQUIRE(near(
        metres.run("feature.get", {{"id", "Wall1"}})["props"]["width"],
        0.2));
}

ATF_TEST_CASE_WITHOUT_HEAD(walls_joints);
ATF_TEST_CASE_BODY(walls_joints)
{
    // A T: the partition stops at the near face; a wall in line goes on
    // without a corner, whatever the widths.
    Fixture fx;
    segment(fx, "L", "A", {0, 0}, "B", {100, 0});
    segment(fx, "T", "C", {50, 0}, "D", {50, 60});
    fx.create({{"type", "point"}, {"name", "E"}, {"params", {200, 0}}});
    fx.create({{"type", "line"}, {"name", "N"}, {"refs", {"B", "E"}}});
    fx.run("geometry.wall", {{"ids", {"L", "T"}}, {"width", 20}});
    fx.run("geometry.wall", {{"ids", {"N"}}, {"width", 10}});
    auto [l, r] = facesOf(fx, "Wall1");
    ATF_REQUIRE(at(l, "start", 0, 10) && at(l, "end", 100, 10));
    std::tie(l, r) = facesOf(fx, "Wall2");
    ATF_REQUIRE(at(l, "start", 40, 10) && at(r, "start", 60, 10));
    std::tie(l, r) = facesOf(fx, "Wall3");
    ATF_REQUIRE(at(l, "start", 100, 5) && at(r, "start", 100, -5));
    // Its line from the other wall's face: the same.
    fx.run("feature.set", {{"id", "C"}, {"params", {50, 10}}});
    std::tie(l, r) = facesOf(fx, "Wall2");
    ATF_REQUIRE(at(l, "start", 40, 10) && at(r, "start", 60, 10));
    // Inside a wall: it is found there, after its faces and its line.
    json hits = fx.run("input.candidates",
                       {{"at", {20, 5}}, {"tolerance", 1}})["features"];
    ATF_REQUIRE_EQ(hits.size(), 1);
    ATF_REQUIRE_EQ(hits[0]["id"],
                   fx.run("feature.get", {{"id", "Wall1"}})["id"]);
    // On another tab, no joint.
    Fixture two;
    segment(two, "L", "A", {0, 0}, "B", {100, 0});
    two.run("geometry.wall", {{"ids", {"L"}}, {"width", 20}});
    two.run("tab.create");
    segment(two, "M", "C", {100, 0}, "D", {100, 50});
    two.run("geometry.wall", {{"ids", {"M"}}, {"width", 20}});
    std::tie(l, r) = facesOf(two, "Wall1");
    ATF_REQUIRE(at(l, "end", 100, 10) && at(r, "end", 100, -10));
    // Nor on another layer, the floor above, even from the same point.
    two.run("tab.activate", {{"tab", "Default"}});
    two.run("layer.create", {{"name", "Upper"}});
    two.create({{"type", "point"}, {"name", "U"}, {"params", {100, -50}}});
    two.create({{"type", "line"}, {"name", "V"}, {"refs", {"B", "U"}}});
    two.run("geometry.wall", {{"ids", {"V"}}, {"width", 20}});
    std::tie(l, r) = facesOf(two, "Wall1");
    ATF_REQUIRE(at(l, "end", 100, 10) && at(r, "end", 100, -10));
    std::tie(l, r) = facesOf(two, "Wall3");
    ATF_REQUIRE(at(l, "start", 110, 0) && at(r, "start", 90, 0));
}

ATF_TEST_CASE_WITHOUT_HEAD(walls_line_first);
ATF_TEST_CASE_BODY(walls_line_first)
{
    // A wall beside its line has a face on it: the line is taken, not
    // the face, though the face is newer.
    for (const char *side : {"left", "right", "center"}) {
        Fixture fx;
        segment(fx, "L", "A", {0, 0}, "B", {100, 0});
        fx.run("geometry.wall",
               {{"ids", {"L"}}, {"width", 20}, {"side", side}});
        const json line = fx.run("feature.get", {{"id", "L"}})["id"];
        for (bool elsewhere : {false, true}) {
            if (elsewhere)
                fx.run("tab.create");
            auto under = [&](double x, double y) {
                return fx.run("input.candidates",
                              {{"at", {x, y}}, {"tolerance", 1}});
            };
            json r = under(30, 0.2);
            ATF_REQUIRE_EQ(r["candidates"][0]["input"]["on"], line);
            ATF_REQUIRE_EQ(r["features"][0]["id"], line);
            r = under(50, 0.2);
            ATF_REQUIRE_EQ(r["candidates"][0]["input"]["feature"], line);
            r = under(0, 0.2);
            ATF_REQUIRE_EQ(r["candidates"][0]["kind"], "point");
            // The face across is there too.
            const double y = side == std::string("left")    ? 20
                             : side == std::string("right") ? -20
                                                            : 10;
            r = under(30, y);
            ATF_REQUIRE_EQ(r["candidates"][0]["kind"], "on");
            ATF_REQUIRE(r["candidates"][0]["input"]["on"] != line);
        }
    }
}

ATF_TEST_CASE_WITHOUT_HEAD(walls_driven);
ATF_TEST_CASE_BODY(walls_driven)
{
    // A room: its inside is measured, and driven, from face to face.
    Fixture fx;
    for (auto [n, x, y] : {std::tuple{"A", 0.0, 0.0}, {"B", 400.0, 0.0},
                           {"C", 400.0, 300.0}, {"D", 0.0, 300.0}})
        fx.create({{"type", "point"}, {"name", n}, {"params", {x, y}}});
    for (auto [n, a, b] : {std::tuple{"AB", "A", "B"}, {"BC", "B", "C"},
                           {"CD", "C", "D"}, {"DA", "D", "A"}})
        fx.create({{"type", "line"}, {"name", n}, {"refs", {a, b}}});
    for (const char *n : {"AB", "CD"})
        fx.create({{"type", "horizontal"}, {"refs", {n}}});
    for (const char *n : {"BC", "DA"})
        fx.create({{"type", "vertical"}, {"refs", {n}}});
    fx.create({{"type", "fixed"}, {"refs", {"A"}}});
    fx.run("geometry.wall",
           {{"ids", {"AB", "BC", "CD", "DA"}}, {"width", 20}});
    // Counterclockwise: the left faces are the inside.
    const json in = facesOf(fx, "Wall2").first["id"],
               out = facesOf(fx, "Wall4").first["id"],
               floor = facesOf(fx, "Wall1").first["id"];
    json d = fx.create({{"type", "distance"}, {"name", "Room"},
                        {"refs", {in, out}},
                        {"props", {{"constraint", true}}}});
    ATF_REQUIRE(near(d["measure"], 380));
    fx.run("feature.set", {{"id", "Room"}, {"strict", true},
                           {"props", {{"value", 500}}}});
    ATF_REQUIRE(near(fx.at("B").x, 520) && near(fx.at("C").x, 520));
    ATF_REQUIRE(near(fx.at("A").x, 0));
    d = fx.create({{"type", "length"}, {"name", "Inside"},
                   {"refs", {floor}}, {"props", {{"constraint", false}}}});
    ATF_REQUIRE(near(d["measure"], 500));
    // A wider wall: the inside stays, the line gives way.
    fx.run("feature.set", {{"id", "Wall2"}, {"props", {{"width", 60}}}});
    ATF_REQUIRE(near(fx.at("B").x, 540));
    // The last use of a face gone, the face stays; its wall gone, it
    // goes, and the line stays.
    fx.run("feature.delete", {{"ids", {"Room"}}});
    fx.run("feature.delete", {{"ids", {"Inside"}}});
    ATF_REQUIRE_EQ(fx.run("feature.list", {{"type", "face"}}).size(), 8);
    fx.run("feature.delete", {{"ids", {"Wall2"}}});
    ATF_REQUIRE_EQ(fx.run("feature.list", {{"type", "face"}}).size(), 6);
    ATF_REQUIRE(fx.session->document().findByName("BC") != nullptr);
    fx.run("edit.undo");
    // Moved, its line moves; hidden, its faces are.
    fx.run("feature.delete", {{"ids", {"AB"}}, {"cascade", true}});
    fx.run("feature.move", {{"ids", {"Wall2"}}, {"by", {10, 0}}});
    ATF_REQUIRE(near(fx.at("B").x, 550));
    fx.run("feature.hide", {{"ids", {"Wall2"}}});
    ATF_REQUIRE(facesOf(fx, "Wall2").first.value("hidden", false));
    // Saved and read again.
    const json saved = documentToJson(fx.session->document());
    Fixture again;
    documentFromJson(again.session->document(), saved);
    ATF_REQUIRE(documentToJson(again.session->document()) == saved);
}

ATF_TEST_CASE_WITHOUT_HEAD(walls_cut_and_copied);
ATF_TEST_CASE_BODY(walls_cut_and_copied)
{
    Fixture fx;
    segment(fx, "L", "A", {0, 0}, "B", {100, 0});
    fx.run("geometry.wall",
           {{"ids", {"L"}}, {"width", 20}, {"side", "left"}});
    // A face of it split: its line is, and the parts are walls.
    const json face = facesOf(fx, "Wall1").first["id"];
    json cut = fx.run("geometry.split",
                      {{"id", face}, {"at", {{30, 20}, {60, 20}}}});
    ATF_REQUIRE_EQ(cut["parts"].size(), 3);
    json walls = json::array();
    for (const json &w : fx.run("feature.list", {{"type", "wall"}}))
        if (w.value("active", true))
            walls.push_back(w);
    ATF_REQUIRE_EQ(walls.size(), 3);
    for (const json &w : walls) {
        ATF_REQUIRE(near(w["props"]["width"], 20));
        ATF_REQUIRE_EQ(w["props"]["side"], "left");
    }
    auto [l, r] = facesOf(fx, walls[1]["id"]);
    ATF_REQUIRE(at(l, "start", 30, 20) && at(r, "end", 60, 0));
    // A door: the middle wall and its line deleted.
    fx.run("feature.delete",
           {{"ids", {walls[1]["id"], cut["parts"][1]["id"]}}});
    std::tie(l, r) = facesOf(fx, walls[2]["id"]);
    ATF_REQUIRE(at(l, "start", 60, 20));
    // Copied with its faces; mirrored, on the other side.
    json dup = fx.run("edit.duplicate", {{"ids", {walls[0]["id"]}},
                                         {"offset", {0, 50}}});
    int faces = 0;
    std::string copy;
    for (const json &f : dup["created"]) {
        faces += f["type"] == "face";
        if (f["type"] == "wall")
            copy = f["id"];
    }
    ATF_REQUIRE_EQ(faces, 2);
    std::tie(l, r) = facesOf(fx, copy);
    ATF_REQUIRE(at(l, "start", 0, 70) && at(r, "end", 30, 50));
    json mirror = fx.run("geometry.symmetry",
                         {{"ids", {walls[0]["id"]}},
                          {"about", {{"frame", "x-axis"}}}});
    for (const json &f : mirror["created"])
        if (f["type"] == "wall")
            copy = f["id"];
    ATF_REQUIRE_EQ(fx.run("feature.get", {{"id", copy}})["props"]["side"],
                   "right");
    std::tie(l, r) = facesOf(fx, copy);
    ATF_REQUIRE(at(r, "start", 0, -20));
}

ATF_TEST_CASE_WITHOUT_HEAD(openings_split_their_wall);
ATF_TEST_CASE_BODY(openings_split_their_wall)
{
    Fixture fx;
    segment(fx, "L", "A", {0, 0}, "B", {1000, 0});
    fx.run("geometry.wall", {{"ids", {"L"}}, {"width", 20}});
    auto get = [&](const std::string &id) {
        return fx.run("feature.get", {{"id", id}});
    };
    auto partsOf = [&](const std::string &of, const char *type) {
        std::map<std::string, json> m;
        const std::string id = get(of)["id"];
        for (const json &f : fx.run("feature.list", {{"type", type}}))
            if (f["refs"][0] == id)
                m[f["props"]["side"]] = f;
        return m;
    };
    ATF_REQUIRE_EQ(get("Wall1")["areas"].size(), 1);
    json door = fx.run("geometry.opening", {{"wall", "L"},
                                            {"at", {200, 3}},
                                            {"kind", "door"},
                                            {"width", 90}});
    ATF_REQUIRE_EQ(door["name"], "Door1");
    ATF_REQUIRE_EQ(door["from"], "start");
    ATF_REQUIRE(near(door["position"], 155));
    // By a face; nearer the other end; a unit.
    json window = fx.run("geometry.opening",
                         {{"wall", partsOf("Wall1", "face")["left"]["id"]},
                          {"at", {700, 10}},
                          {"kind", "window"},
                          {"width", "10 cm"}});
    ATF_REQUIRE_EQ(window["from"], "end");
    ATF_REQUIRE(near(window["position"], 250));
    // Three stretches, each with its faces; the sides are lines.
    ATF_REQUIRE_EQ(get("Wall1")["areas"].size(), 3);
    auto first = partsOf("Wall1", "face"), second = partsOf("Door1", "face"),
         third = partsOf("Window1", "face");
    ATF_REQUIRE(at(first["left"], "start", 0, 10) &&
                at(first["left"], "end", 155, 10));
    ATF_REQUIRE(at(second["right"], "start", 245, -10) &&
                at(second["right"], "end", 650, -10));
    ATF_REQUIRE(at(third["left"], "start", 750, 10) &&
                at(third["left"], "end", 1000, 10));
    auto sides = partsOf("Door1", "jamb");
    ATF_REQUIRE(at(sides["start"], "start", 155, -10) &&
                at(sides["end"], "end", 245, 10));
    // The wall longer: each keeps to its end.
    fx.run("feature.set", {{"id", "B"}, {"params", {1100, 0}}});
    ATF_REQUIRE(at(partsOf("Door1", "jamb")["start"], "end", 155, 10));
    ATF_REQUIRE(at(partsOf("Window1", "jamb")["end"], "end", 850, 10));
    // Thicker, they go through it.
    fx.run("feature.set", {{"id", "Wall1"}, {"props", {{"width", 40}}}});
    ATF_REQUIRE(at(partsOf("Door1", "jamb")["start"], "end", 155, 20));
    // Its side constrained: the door goes, not the wall.
    json d = fx.create({{"type", "distance"}, {"name", "D"},
                        {"refs", {"A", partsOf("Door1", "jamb")["start"]
                                           ["id"]}},
                        {"props", {{"constraint", true}, {"value", 300}}}});
    ATF_REQUIRE(d["solve"]["converged"]);
    ATF_REQUIRE(near(get("Door1")["params"][0], 300));
    ATF_REQUIRE(near(fx.at("B").x, 1100) && near(fx.at("A").x, 0));
    fx.run("feature.set", {{"id", "D"}, {"strict", true},
                           {"props", {{"value", 400}}}});
    ATF_REQUIRE(near(get("Door1")["params"][0], 400));
    // Deleted, the wall is whole again there.
    fx.run("feature.delete", {{"ids", {"D"}}});
    ATF_REQUIRE_EQ(partsOf("Door1", "jamb").size(), 2);
    fx.run("feature.delete", {{"ids", {"Door1"}}});
    ATF_REQUIRE_EQ(get("Wall1")["areas"].size(), 2);
    ATF_REQUIRE(at(partsOf("Wall1", "face")["left"], "end", 750, 20));
    ATF_REQUIRE_EQ(fx.run("feature.list", {{"type", "jamb"}}).size(), 2);
    // The wall deleted, its openings go with it.
    fx.run("feature.delete", {{"ids", {"Wall1"}}});
    ATF_REQUIRE_EQ(fx.run("feature.list").size(), 3);
}

ATF_TEST_CASE_WITHOUT_HEAD(openings_fit_and_slide);
ATF_TEST_CASE_BODY(openings_fit_and_slide)
{
    Fixture fx;
    segment(fx, "L", "A", {0, 0}, "B", {500, 0});
    fx.create({{"type", "point"}, {"name", "C"}, {"params", {500, 300}}});
    fx.create({{"type", "line"}, {"name", "M"}, {"refs", {"B", "C"}}});
    fx.run("geometry.wall", {{"ids", {"L", "M"}}, {"width", 20}});
    auto open = [&](double x, double w) {
        return json{{"wall", "L"}, {"at", {x, 0}}, {"width", w}};
    };
    auto get = [&](const std::string &id) {
        return fx.run("feature.get", {{"id", id}});
    };
    // Where it would be, without making it.
    json would = fx.run("geometry.openingAt", open(499, 100));
    ATF_REQUIRE(near(would["area"][0][0], 390) &&
                near(would["area"][2][0], 490) &&
                near(would["area"][2][1], 10));
    ATF_REQUIRE(!would.contains("problem"));
    ATF_REQUIRE(
        fx.run("geometry.openingAt", open(100, 600)).contains("problem"));
    ATF_REQUIRE_EQ(fx.run("feature.list", {{"type", "opening"}}).size(), 0);
    // As near as it fits: clear of the corner's inside.
    json o = fx.run("geometry.opening", open(499, 100));
    ATF_REQUIRE_EQ(o["name"], "Opening1");
    ATF_REQUIRE(near(o["position"], 10) && o["from"] == "end");
    // No room: too wide, over another; nothing is left of it.
    ATF_REQUIRE_EQ(errorCode(fx, "geometry.opening", open(100, 600)),
                   "no-room");
    ATF_REQUIRE_EQ(errorCode(fx, "geometry.opening", open(420, 50)),
                   "no-room");
    ATF_REQUIRE_EQ(fx.run("feature.list", {{"type", "opening"}}).size(), 1);
    fx.create({{"type", "point"}, {"name", "E"}, {"params", {0, 900}}});
    fx.create({{"type", "line"}, {"name", "N"}, {"refs", {"A", "E"}}});
    ATF_REQUIRE_EQ(errorCode(fx, "geometry.opening",
                             {{"wall", "N"}, {"at", {0, 0}}}),
                   "no-wall");
    // Dragged along, and no further than the wall.
    fx.run("feature.move", {{"ids", {"Opening1"}}, {"by", {-200, 70}}});
    ATF_REQUIRE(near(get("Opening1")["params"][0], 190));
    ATF_REQUIRE_EQ(get("Opening1")["props"]["from"], "start");
    ATF_REQUIRE(near(fx.at("A").y, 0) && near(fx.at("B").y, 0));
    fx.run("feature.move", {{"ids", {"Opening1"}}, {"by", {-900, 0}}});
    ATF_REQUIRE(near(get("Opening1")["params"][0], 0));
    // Another like it, in the same wall.
    json dup = fx.run("edit.duplicate", {{"ids", {"Opening1"}},
                                         {"offset", {30, 0}}});
    ATF_REQUIRE_EQ(dup["created"][0]["name"], "Opening2");
    ATF_REQUIRE_EQ(get("Opening2").value("problem", ""), "");
    ATF_REQUIRE_EQ(errorCode(fx, "edit.copy", {{"ids", {"Opening2"}}}),
                   "needs-wall");
    // The wall too short: said, and all is well again after.
    fx.run("feature.set", {{"id", "Opening2"}, {"params", {260}}});
    fx.run("feature.set", {{"id", "B"}, {"params", {300, 0}}});
    ATF_REQUIRE(get("Opening2").contains("problem"));
    ATF_REQUIRE(!get("Opening1").contains("problem"));
    fx.run("edit.undo");
    ATF_REQUIRE(!get("Opening2").contains("problem"));
    fx.run("feature.set", {{"id", "Opening2"}, {"params", {50}}});
    ATF_REQUIRE_EQ(get("Opening2")["problem"], "Opening2 meets Opening1");
}

ATF_TEST_CASE_WITHOUT_HEAD(openings_cut_copied_saved);
ATF_TEST_CASE_BODY(openings_cut_copied_saved)
{
    Fixture fx;
    segment(fx, "L", "A", {0, 0}, "B", {1000, 0});
    fx.run("geometry.wall", {{"ids", {"L"}}, {"width", 20}});
    for (double x : {200.0, 800.0})
        fx.run("geometry.opening", {{"wall", "L"}, {"at", {x, 0}},
                                    {"kind", "door"}, {"width", 100}});
    auto get = [&](const std::string &id) {
        return fx.run("feature.get", {{"id", id}});
    };
    const json before = get("Door2")["areas"];
    ATF_REQUIRE_EQ(errorCode(fx, "geometry.split",
                             {{"id", "L"}, {"at", {{210, 0}}}}),
                   "opening-there");
    fx.run("geometry.split", {{"id", "L"}, {"at", {{500, 0}}}});
    // Each on its part, where it was.
    ATF_REQUIRE(get("Door1")["refs"][0] != get("Door2")["refs"][0]);
    ATF_REQUIRE(get("Door2").value("active", true));
    for (int i = 0; i < 4; ++i)
        for (int k = 0; k < 2; ++k)
            ATF_REQUIRE(near(get("Door2")["areas"][0][i][k],
                             before[0][i][k]));
    // Now older than their walls: saved, and read again.
    const json saved = documentToJson(fx.session->document());
    Fixture again;
    documentFromJson(again.session->document(), saved);
    ATF_REQUIRE(documentToJson(again.session->document()) == saved);
    // Their wall copied, and mirrored, with them.
    const std::string wall = get("Door1")["refs"][0];
    fx.run("edit.duplicate", {{"ids", {wall}}, {"offset", {0, 300}}});
    ATF_REQUIRE_EQ(fx.run("feature.list", {{"type", "opening"}}).size(), 3);
    json mirror = fx.run("geometry.symmetry",
                         {{"ids", {wall}}, {"about", {{"frame", "x-axis"}}}});
    int doors = 0;
    for (const json &f : mirror["created"])
        if (f["type"] == "opening") {
            ++doors;
            ATF_REQUIRE_EQ(get(f["id"])["props"]["swing"], "right");
        }
    ATF_REQUIRE_EQ(doors, 1);
}

ATF_TEST_CASE_WITHOUT_HEAD(newer_input_reopens);
ATF_TEST_CASE_BODY(newer_input_reopens)
{
    Fixture fx;
    segment(fx, "L", "A", {0, 0}, "B", {50, 0});
    fx.create({{"type", "point"}, {"name", "C"}, {"params", {90, 0}}});
    fx.run("feature.set", {{"id", "L"}, {"refs", {"A", "C"}}});
    const json saved = documentToJson(fx.session->document());
    Fixture again;
    documentFromJson(again.session->document(), saved);
    ATF_REQUIRE(documentToJson(again.session->document()) == saved);
    fx.run("edit.copy", {{"ids", {"L"}}});
    fx.run("edit.paste");
    ATF_REQUIRE_EQ(fx.run("feature.list", {{"type", "line"}}).size(), 2);
    // A cycle, or an input that is not there, is still refused.
    for (const char *with : {"L", "1"}) {
        json bad = saved;
        const std::string id = fx.run("feature.get", {{"id", "L"}})["id"];
        for (json &f : bad["features"])
            if (f["id"] == id)
                f["refs"][1] = std::string(with) == "L" ? id : with;
        Fixture other;
        ATF_REQUIRE_THROW(Error,
                          documentFromJson(other.session->document(), bad));
    }
}

// An arc across 180 degrees is the same arc once copied, mirrored or
// pasted; one saved with its end before its start goes around to it.
ATF_TEST_CASE_WITHOUT_HEAD(arcs_across_180);
ATF_TEST_CASE_BODY(arcs_across_180)
{
    // Turns counterclockwise from start to end, in degrees.
    auto sweep = [](Fixture &fx, const json &id) {
        const json p = fx.run("feature.get", {{"id", id}})["params"];
        return p[4].get<double>() - p[3].get<double>();
    };
    for (const auto &[start, end] : std::vector<std::pair<double, double>>{
             {170, 200}, {10, 350}, {-30, 30}, {0, 360}, {200, 530}}) {
        Fixture fx;
        fx.create({{"type", "arc"}, {"name", "K"},
                   {"params", {0, 0, 10, start, end}}});
        fx.create({{"type", "line"}, {"name", "Axis"},
                   {"refs", {{50, 0}, {50, 10}}}});
        const double mid = (start + end) / 2 * std::acos(-1.0) / 180;
        const double x = 10 * std::cos(mid), y = 10 * std::sin(mid);
        fx.run("edit.copy", {{"ids", {"K"}}});
        struct Copy {
            json id;
            double x, y; ///< where its middle is
        };
        const std::vector<Copy> copies = {
            {fx.run("edit.duplicate", {{"ids", {"K"}}, {"offset", {5, 7}}})
                 ["created"][0]["id"], x + 5, y + 7},
            {fx.run("geometry.symmetry", {{"ids", {"K"}}, {"about", "Axis"}})
                 ["created"][0]["id"], 100 - x, y},
            {fx.run("geometry.symmetry",
                    {{"ids", {"K"}}, {"about", {{"frame", "origin"}}}})
                 ["created"][0]["id"], -x, -y},
            {fx.run("edit.paste")["created"][0]["id"], x, y}};
        for (const Copy &c : copies) {
            ATF_REQUIRE(near(sweep(fx, c.id), end - start));
            const json at = fx.run("feature.get", {{"id", c.id}})
                                ["vertices"]["middle"];
            ATF_REQUIRE(near(at[0], c.x));
            ATF_REQUIRE(near(at[1], c.y));
        }
        if (end - start < 360) // cut where its middle is
            fx.run("geometry.split",
                   {{"id", copies[0].id},
                    {"at", {{copies[0].x, copies[0].y}}}});
    }
    // As copies were saved before: 30 degrees across 180, not 330 back.
    Fixture fx;
    fx.create({{"type", "arc"}, {"name", "Old"},
               {"params", {0, 0, 10, 170, -160}}});
    const json middle = fx.run("feature.get", {{"id", "Old"}})
                            ["vertices"]["middle"];
    const double a = 185 * std::acos(-1.0) / 180;
    ATF_REQUIRE(near(middle[0], 10 * std::cos(a)));
    ATF_REQUIRE(near(middle[1], 10 * std::sin(a)));
    fx.run("geometry.split", {{"id", "Old"}, {"at", {middle}}});
}

ATF_TEST_CASE_WITHOUT_HEAD(opening_measured_from);
ATF_TEST_CASE_BODY(opening_measured_from)
{
    // Measured from the other end, an opening stays where it is, and
    // keeps its distance from that end when the wall gets longer.
    Fixture fx;
    fx.create({{"type", "line"},
               {"name", "L"},
               {"refs", {{0, 0}, {5000, 0}}}});
    fx.run("geometry.wall", {{"ids", {"L"}}, {"width", 200}});
    fx.run("geometry.opening", {{"wall", "L"},
                                {"at", {1500, 0}},
                                {"width", 1000},
                                {"name", "Hole"}});
    auto middle = [&] {
        return fx.run("feature.get",
                      {{"id", "Hole"}})["vertices"]["middle"][0]
            .get<double>();
    };
    ATF_REQUIRE(near(middle(), 1500));
    json r = fx.run("geometry.measureOpening",
                    {{"id", "Hole"}, {"from", "end"}});
    ATF_REQUIRE(near(r["position"], 3000));
    ATF_REQUIRE(near(middle(), 1500));
    r = fx.run("geometry.measureOpening",
               {{"id", "Hole"}, {"from", "start"}});
    ATF_REQUIRE(near(r["position"], 1000));
    ATF_REQUIRE_EQ(errorCode(fx, "geometry.measureOpening",
                             {{"id", "L"}, {"from", "end"}}),
                   "bad-params");
    ATF_REQUIRE(errorCode(fx, "geometry.measureOpening",
                          {{"id", "Hole"}, {"from", "top"}}) != "none");
    ATF_REQUIRE(near(middle(), 1500));
}

ATF_INIT_TEST_CASES(tcs)
{
    ATF_ADD_TEST_CASE(tcs, commands_documented);
    ATF_ADD_TEST_CASE(tcs, opening_measured_from);
    ATF_ADD_TEST_CASE(tcs, cut_paste_between_tabs);
    ATF_ADD_TEST_CASE(tcs, plugin_registers);
    ATF_ADD_TEST_CASE(tcs, rectangle_fully_constrained);
    ATF_ADD_TEST_CASE(tcs, conflict_leaves_geometry);
    ATF_ADD_TEST_CASE(tcs, annotation_does_not_constrain);
    ATF_ADD_TEST_CASE(tcs, coincident_and_on_curve);
    ATF_ADD_TEST_CASE(tcs, angle_to_axis_and_tangent);
    ATF_ADD_TEST_CASE(tcs, symmetric_and_midpoint);
    ATF_ADD_TEST_CASE(tcs, guide_drives_anchored_points);
    ATF_ADD_TEST_CASE(tcs, anonymous_promoted_and_released);
    ATF_ADD_TEST_CASE(tcs, delete_cascade_and_save);
    ATF_ADD_TEST_CASE(tcs, last_input_gives_way);
    ATF_ADD_TEST_CASE(tcs, newest_gives_way);
    ATF_ADD_TEST_CASE(tcs, displacement_ignores_units);
    ATF_ADD_TEST_CASE(tcs, guide_anchor_and_removal);
    ATF_ADD_TEST_CASE(tcs, split_line);
    ATF_ADD_TEST_CASE(tcs, cut_and_relimit);
    ATF_ADD_TEST_CASE(tcs, cut_circle_gives_arcs);
    ATF_ADD_TEST_CASE(tcs, symmetry_feature);
    ATF_ADD_TEST_CASE(tcs, duplicate_copy_paste);
    ATF_ADD_TEST_CASE(tcs, construction_is_fixed);
    ATF_ADD_TEST_CASE(tcs, vertex_and_click_inputs);
    ATF_ADD_TEST_CASE(tcs, polyline_segments_and_arcs);
    ATF_ADD_TEST_CASE(tcs, fixed_feature);
    ATF_ADD_TEST_CASE(tcs, delete_reassign_and_cascade);
    ATF_ADD_TEST_CASE(tcs, delete_cutter_reassign);
    ATF_ADD_TEST_CASE(tcs, cut_arcs);
    ATF_ADD_TEST_CASE(tcs, macro_unnamed_features);
    ATF_ADD_TEST_CASE(tcs, input_candidates);
    ATF_ADD_TEST_CASE(tcs, geometry_before_guide);
    ATF_ADD_TEST_CASE(tcs, tools_listed);
    ATF_ADD_TEST_CASE(tcs, move_features);
    ATF_ADD_TEST_CASE(tcs, legacy_drawings);
    ATF_ADD_TEST_CASE(tcs, custom_attributes);
    ATF_ADD_TEST_CASE(tcs, feature_graphics);
    ATF_ADD_TEST_CASE(tcs, point_markers);
    ATF_ADD_TEST_CASE(tcs, snap_along_onto_curve);
    ATF_ADD_TEST_CASE(tcs, uc_split_distance_vertical);
    ATF_ADD_TEST_CASE(tcs, collinear_lines);
    ATF_ADD_TEST_CASE(tcs, distance_between_lines);
    ATF_ADD_TEST_CASE(tcs, dimension_values);
    ATF_ADD_TEST_CASE(tcs, walls_corners);
    ATF_ADD_TEST_CASE(tcs, walls_joints);
    ATF_ADD_TEST_CASE(tcs, walls_line_first);
    ATF_ADD_TEST_CASE(tcs, walls_driven);
    ATF_ADD_TEST_CASE(tcs, walls_cut_and_copied);
    ATF_ADD_TEST_CASE(tcs, arcs_across_180);
    ATF_ADD_TEST_CASE(tcs, openings_split_their_wall);
    ATF_ADD_TEST_CASE(tcs, openings_fit_and_slide);
    ATF_ADD_TEST_CASE(tcs, openings_cut_copied_saved);
    ATF_ADD_TEST_CASE(tcs, newer_input_reopens);
}
