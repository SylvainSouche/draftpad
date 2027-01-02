// The sample drawings of test/samples: each script makes the drawing
// saved beside it, fully constrained with nothing redundant, and each of
// its dimensions can be changed and is followed.
#include "drawings.h"

#include <atf-c++.hpp>

#include <dp/Error.h>
#include <dp/Solver.h>

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

using namespace drawings;
namespace fs = std::filesystem;

namespace {

const fs::path kSamples = SAMPLES_DIR;
/// In seconds: the house has hundreds of dimensions to change, and takes
/// five times as long with the sanitizers.
const char *const kTimeout = "3600";

bool near(double a, double b)
{
    return std::abs(a - b) <= 1e-6 * std::max(1.0, std::abs(b));
}

/// Two results alike: numbers to a millionth, the rest the same.
bool alike(const json &a, const json &b)
{
    if (a.is_number() && b.is_number())
        return near(a.get<double>(), b.get<double>());
    if (a.type() != b.type() || a.size() != b.size())
        return false;
    if (!a.is_structured())
        return a == b;
    auto i = a.begin();
    auto j = b.begin();
    for (; i != a.end(); ++i, ++j)
        if ((a.is_object() && i.key() != j.key()) || !alike(*i, *j))
            return false;
    return true;
}

/// Solved, nothing free, nothing redundant, nothing that does not fit.
void requireSound(Session &s, const std::string &when)
{
    const SolveReport &r = s.lastSolve(); // of the command just run
    std::string wrong;
    if (!r.converged)
        wrong = "does not solve";
    else if (r.dof != 0)
        wrong = std::to_string(r.dof) + " degrees of freedom";
    else if (!r.overConstraints.empty())
        wrong = "redundant constraints";
    const json features = s.execute("feature.list", json::object());
    for (const json &f : features)
        if (f.contains("problem"))
            wrong = f["problem"];
    if (!wrong.empty())
        ATF_FAIL(when + ": " + wrong);
}

void sample(const std::string &name)
{
    std::ifstream in(kSamples / (name + ".lua"));
    ATF_REQUIRE(in.good());
    std::stringstream code;
    code << in.rdbuf();
    Registry registry;
    load(registry);
    Session made(registry);
    made.execute("script.run", {{"code", code.str()}, {"name", name}});
    requireSound(made, "as made");

    // The drawing saved is the one the script makes, but for its ids.
    Session saved(registry);
    saved.execute("document.open",
                  {{"path", (kSamples / (name + ".json")).string()},
                   {"readOnly", true}});
    saved.solve();
    requireSound(saved, "as saved");
    const json a = made.execute("feature.list", json::object());
    const json b = saved.execute("feature.list", json::object());
    ATF_REQUIRE_EQ(a.size(), b.size());
    for (std::size_t i = 0; i < a.size(); ++i)
        for (const char *key : {"type", "name", "params", "props", "style",
                                "vertices", "areas", "measure", "state"})
            if (!alike(a[i].value(key, json()), b[i].value(key, json())))
                ATF_FAIL("feature " + std::to_string(i) + ", a " +
                         a[i]["type"].get<std::string>() + ": " + key +
                         " differs from the drawing saved; run "
                         "scripts/make_samples.py");

    // Each dimension, a twentieth more and less.
    int dimensions = 0;
    for (const json &f : a) {
        if (f["role"] != "constraint" || !f.contains("measure"))
            continue;
        ++dimensions;
        const double value = f["props"]["value"];
        for (double factor : {1.05, 0.95}) {
            const std::string when = f["name"].get<std::string>() + " " +
                                     std::to_string(value * factor);
            try {
                made.execute("feature.set",
                             {{"id", f["id"]},
                              {"props", {{"value", value * factor}}},
                              {"strict", true}});
            } catch (const Error &e) {
                ATF_FAIL(when + ": " + e.what());
            }
            requireSound(made, when);
            const json now =
                made.execute("feature.get", {{"id", f["id"]}});
            ATF_REQUIRE(near(now["measure"], value * factor));
            made.execute("edit.undo", json::object());
        }
    }
    std::printf("%s: %zu features, %d dimensions\n", name.c_str(),
                a.size(), dimensions);
    ATF_REQUIRE(dimensions >= 5);
}

} // namespace

#define SAMPLES(X)                                                         \
    X(building, flat)                                                      \
    X(building, house)                                                     \
    X(building, stair)                                                     \
    X(mechanical, flange)                                                  \
    X(mechanical, connecting_rod)                                          \
    X(mechanical, bracket)                                                 \
    X(mechanical, stepped_shaft)                                           \
    X(civil, retaining_wall)                                               \
    X(civil, truss_bridge)                                                 \
    X(civil, road_junction)

#define CASE(field, name)                                                  \
    ATF_TEST_CASE(name);                                                   \
    ATF_TEST_CASE_HEAD(name) { set_md_var("timeout", kTimeout); }          \
    ATF_TEST_CASE_BODY(name) { sample(#field "/" #name); }
SAMPLES(CASE)

// The parts or trades of each sample, a layer each, but for the house.
const std::map<std::string, std::set<std::string>> kParts = {
    {"building/flat",
     {"Flat: walls", "Flat: fixtures", "Flat: electricity", "Flat: water",
      "Flat: drainage", "Flat: ventilation"}},
    {"building/stair",
     {"Concrete", "Walls", "Reinforcement", "Finishes", "Railing", "Plan",
      "Hatching"}},
    {"mechanical/flange",
     {"Flanges", "Bolts", "Pipes", "Gasket", "Centre lines", "Hatching"}},
    {"mechanical/connecting_rod",
     {"Rod", "Shells and bush", "Bolts", "Oil ways", "Centre lines",
      "Hatching"}},
    {"mechanical/bracket",
     {"Bracket", "Bush", "Hidden lines", "Centre lines", "Hatching"}},
    {"mechanical/stepped_shaft",
     {"Shaft", "Bearings", "Gear", "Keys", "Sections", "View from above",
      "Centre lines", "Hatching"}},
    {"civil/retaining_wall",
     {"Concrete", "Blinding", "Reinforcement", "Drainage", "Ground",
      "Guard rail", "Elevation", "Hatching"}},
    {"civil/truss_bridge",
     {"Truss", "Gussets", "Deck", "Bearings", "Piers", "Piles", "River",
      "Plan", "Cross-section", "Hatching"}},
    {"civil/road_junction",
     {"Center lines", "Kerbs and footways", "Markings", "Drains", "Houses",
      "Water", "Lighting", "Trees", "Cross-section"}},
};

/// What a saved sample shows.
struct Content {
    std::map<std::string, int> on;    ///< geometry shown, by layer name
    std::map<std::string, int> rooms; ///< notes, by their first word
    std::size_t layers = 0;
};

Content contentOf(const std::string &name)
{
    Registry registry;
    load(registry);
    Session s(registry);
    s.execute("document.open",
              {{"path", (kSamples / (name + ".json")).string()},
               {"readOnly", true}});
    Content c;
    std::map<std::string, std::string> layers; // name by id
    const json tabs = s.execute("tab.list", json::object());
    for (const json &l : tabs["tabs"][0]["layers"])
        layers[l["id"]] = l["name"];
    c.layers = layers.size();
    for (const json &f : s.execute("feature.list", json::object())) {
        if (f["role"] == "geometry" && !f.value("hidden", false))
            ++c.on[layers.at(f["layer"])];
        if (f["type"] == "text") {
            const std::string text = f["props"]["text"];
            ++c.rooms[text.substr(0, text.find(' '))];
        }
    }
    return c;
}

ATF_TEST_CASE_WITHOUT_HEAD(sample_parts);
ATF_TEST_CASE_BODY(sample_parts)
{
    for (const auto &[name, parts] : kParts) {
        Content c = contentOf(name);
        for (const std::string &part : parts)
            if (c.on[part] < 3)
                ATF_FAIL(name + ": nothing much on " + part);
    }
#define KNOWN(field, name)                                                 \
    ATF_REQUIRE(kParts.count(#field "/" #name) ||                          \
                std::string(#name) == "house");
    SAMPLES(KNOWN)
}

// The house is a whole one: three floors, all there is on each, a layer a
// trade, and the rooms of a family.
ATF_TEST_CASE_WITHOUT_HEAD(house_layers);
ATF_TEST_CASE_BODY(house_layers)
{
    Content c = contentOf("building/house");
    ATF_REQUIRE_EQ(c.layers, 18u);
    for (const char *floor : {"Basement", "Ground floor", "Upper floor"})
        for (const char *trade : {"walls", "fixtures", "electricity",
                                  "water", "drainage", "heating"})
            ATF_REQUIRE(c.on[std::string(floor) + ": " + trade] >= 10);
    ATF_REQUIRE_EQ(c.rooms["Kitchen"], 1);
    ATF_REQUIRE_EQ(c.rooms["Bedroom"], 5);
    ATF_REQUIRE_EQ(c.rooms["Bathroom"], 2);
    ATF_REQUIRE_EQ(c.rooms["Toilet"], 2);
}

// No sample without a case above.
ATF_TEST_CASE_WITHOUT_HEAD(all_tested);
ATF_TEST_CASE_BODY(all_tested)
{
    std::set<std::string> tested, there;
#define NAME(field, name) tested.insert(#field "/" #name);
    SAMPLES(NAME)
    for (const auto &e : fs::recursive_directory_iterator(kSamples))
        if (e.path().extension() == ".lua" ||
            e.path().extension() == ".json")
            there.insert(e.path()
                             .lexically_relative(kSamples)
                             .replace_extension()
                             .generic_string());
    ATF_REQUIRE(tested == there);
}

ATF_INIT_TEST_CASES(tcs)
{
#define ADD(field, name) ATF_ADD_TEST_CASE(tcs, name);
    SAMPLES(ADD)
    ATF_ADD_TEST_CASE(tcs, sample_parts);
    ATF_ADD_TEST_CASE(tcs, house_layers);
    ATF_ADD_TEST_CASE(tcs, all_tested);
}
