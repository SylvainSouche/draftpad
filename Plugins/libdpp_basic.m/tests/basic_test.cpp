// Tests of the basic plugin through the core's commands, as a script
// or the GUI would drive them.
#include <atf-c++.hpp>

#include <dp/Error.h>
#include <dp/Plugin.h>
#include <dp/Registry.h>
#include <dp/Session.h>

#include <cmath>

extern "C" const DpPluginInfo *dpPluginEntry(void);

using namespace dp;
using nlohmann::json;

namespace {

/// A registry with the core commands and the basic plugin.
struct Fixture {
    Registry registry;
    std::unique_ptr<Session> session;

    Fixture()
    {
        registerCoreCommands(registry);
        PluginLoadResult r =
            PluginLoader::registerPlugin(*dpPluginEntry(), registry);
        if (!r.loaded)
            throw std::runtime_error(r.error);
        session = std::make_unique<Session>(registry);
    }

    json run(const std::string &cmd, json params = json::object())
    {
        return session->execute(cmd, params);
    }

    json create(json params) { return run("feature.create", params); }

    Vec2 at(const std::string &name)
    {
        const Feature *f = session->document().findByName(name);
        return {f->params[0], f->params[1]};
    }

    std::string state(const std::string &name)
    {
        return run("feature.get", {{"id", name}})["state"];
    }
};

bool near(double a, double b) { return std::abs(a - b) < 1e-6; }

std::string errorCode(Fixture &fx, const std::string &cmd, json p)
{
    try {
        fx.run(cmd, p);
    } catch (const Error &e) {
        return e.code();
    }
    return "none";
}

/// A segment between two new named points.
void segment(Fixture &fx, const std::string &name, const std::string &a,
             Vec2 pa, const std::string &b, Vec2 pb)
{
    fx.create({{"type", "point"}, {"name", a}, {"params", {pa.x, pa.y}}});
    fx.create({{"type", "point"}, {"name", b}, {"params", {pb.x, pb.y}}});
    fx.create({{"type", "line"}, {"name", name}, {"refs", {a, b}}});
}

} // namespace

ATF_TEST_CASE_WITHOUT_HEAD(plugin_registers);
ATF_TEST_CASE_BODY(plugin_registers)
{
    Fixture fx;
    for (const char *t : {"point", "line", "circle", "arc", "guide",
                          "text", "coincident", "horizontal", "vertical",
                          "parallel", "orthogonal", "tangent",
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
    // Turned into a constraint, it holds its value.
    fx.run("feature.set", {{"id", a["name"]},
                           {"props", {{"constraint", true}}}});
    fx.run("feature.set", {{"id", "B"}, {"params", {6, 0}}});
    ATF_REQUIRE(near((fx.at("B") - fx.at("A")).norm(), 5));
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

ATF_INIT_TEST_CASES(tcs)
{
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
}
