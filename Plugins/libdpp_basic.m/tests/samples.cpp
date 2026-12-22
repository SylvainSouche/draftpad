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
#include <set>
#include <sstream>

using namespace drawings;
namespace fs = std::filesystem;

namespace {

const fs::path kSamples = SAMPLES_DIR;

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
    const SolveReport r = s.solve();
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
    ATF_TEST_CASE_WITHOUT_HEAD(name);                                      \
    ATF_TEST_CASE_BODY(name) { sample(#field "/" #name); }
SAMPLES(CASE)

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
    ATF_ADD_TEST_CASE(tcs, all_tested);
}
