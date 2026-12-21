// How the constraint solver scales: chains of 10 to 4000 constraints, and
// buildings of 1 to 20 floors, timed. Kyua runs each case in a process of
// its own, so that the peak memory is that of its size.
// scripts/solver_scale.py runs them under limits of time and memory, and
// prints a table.
#include "drawings.h"

#include <atf-c++.hpp>

#include <dp/Solver.h>

#include <chrono>
#include <cstdio>

#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#else
#include <sys/resource.h>
#endif

using namespace drawings;

namespace {

/// The most memory the process has had so far, in MB.
double peakMemory()
{
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS c{};
    K32GetProcessMemoryInfo(GetCurrentProcess(), &c, sizeof c);
    return double(c.PeakWorkingSetSize) / (1 << 20);
#else
    rusage u{};
    getrusage(RUSAGE_SELF, &u);
#ifdef __APPLE__
    return double(u.ru_maxrss) / (1 << 20); // bytes
#else
    return double(u.ru_maxrss) / 1024; // kilobytes
#endif
#endif
}

/// A staircase of segments, each horizontal or vertical and 10 long, from
/// a fixed point: every constraint depends on those before it.
struct Chain {
    Document doc;
    std::vector<Id> points;
    Id lastLength = 0;

    Chain(const Registry &registry, int constraints) : doc(registry)
    {
        points.push_back(point(doc, 0, 0));
        add(doc, "fixed", {points[0]}, {{"x", 0}, {"y", 0}});
        double x = 0, y = 0;
        for (int made = 1; made < constraints;) {
            const bool across = points.size() % 2 == 1;
            (across ? x : y) += 10;
            points.push_back(point(doc, x, y));
            const Id id = add(doc, "line",
                              {points[points.size() - 2], points.back()});
            add(doc, across ? "horizontal" : "vertical", {id});
            if (++made < constraints) {
                lastLength = add(doc, "length", {id}, {{"value", 10}});
                ++made;
            }
        }
    }

    /// Every point but the first off its place by up to 1, the same way
    /// each time.
    void disturb()
    {
        unsigned seed = 1;
        auto off = [&] {
            seed = seed * 1103515245u + 12345u;
            return ((seed >> 16) % 2001) / 1000.0 - 1;
        };
        for (std::size_t i = 1; i < points.size(); ++i) {
            std::vector<double> p = doc.get(points[i]).params;
            p[0] += off();
            p[1] += off();
            doc.setParams(points[i], p);
        }
    }
};

/// Solves, prints what it took, and checks the result: how free it is,
/// and that nothing is redundant. In a chain one length is missing.
void measure(const char *what, int constraints, Document &doc, int dof = 1)
{
    const auto start = std::chrono::steady_clock::now();
    const SolveReport r = Solver::solve(doc);
    const std::chrono::duration<double> took =
        std::chrono::steady_clock::now() - start;
    std::printf("SCALE constraints=%d what=%s variables=%d equations=%d "
                "iterations=%d seconds=%.6f peak_mb=%.1f\n",
                constraints, what, r.variables, r.equations, r.iterations,
                took.count(), peakMemory());
    std::fflush(stdout);
    ATF_REQUIRE(r.converged);
    ATF_REQUIRE_EQ(r.dof, dof);
    ATF_REQUIRE(r.overConstraints.empty());
}

void scale(int constraints)
{
    Registry registry;
    load(registry);
    Chain chain(registry, constraints);
    // Solved already, as after opening it: only analysed.
    measure("check", constraints, chain.doc);
    // The last dimension changed: the newest geometry gives way.
    Feature length = chain.doc.get(chain.lastLength);
    length.props["value"] = 12;
    chain.doc.replace(length);
    measure("edit", constraints, chain.doc);
    // Everything out of place.
    chain.disturb();
    measure("all", constraints, chain.doc);
}

/// A building, a floor a tab: 20 flats a floor in two rows of ten, each
/// of 3 rooms by 3, so walls that all join, each with a door in it.
void building(int floors)
{
    Registry registry;
    load(registry);
    Document doc(registry);
    std::vector<Plan> plans;
    for (int floor = 0; floor < floors; ++floor) {
        if (floor > 0)
            doc.setActiveTab(doc.addTab());
        plans.emplace_back(doc, 30, 6);
    }
    int constraints = 0;
    for (const auto &[id, f] : doc.features())
        constraints += doc.typeOf(f).role(f) == Role::Constraint;
    std::printf("BUILDING floors=%d features=%zu\n", floors,
                doc.features().size());
    measure("check", constraints, doc, 0);
    // A room made wider, on the last floor: all that follows moves.
    Feature f = doc.get(plans.back().dimensions[15]);
    f.props["value"] = 4300;
    doc.replace(f);
    measure("edit", constraints, doc, 0);
    // Everything out of place.
    Dice dice(1);
    for (const Plan &plan : plans)
        for (Id id : plan.points) {
            std::vector<double> p = doc.get(id).params;
            for (double &x : p)
                x += dice.between(-40, 40);
            doc.setParams(id, p);
        }
    measure("all", constraints, doc, 0);
}

} // namespace

#define SCALE_CASE(n)                                                       \
    ATF_TEST_CASE(scale_##n);                                               \
    ATF_TEST_CASE_HEAD(scale_##n)                                           \
    {                                                                       \
        set_md_var("descr", "solves a chain of " #n " constraints");        \
        set_md_var("timeout", "3600");                                         \
    }                                                                       \
    ATF_TEST_CASE_BODY(scale_##n) { scale(n); }

SCALE_CASE(10)
SCALE_CASE(100)
SCALE_CASE(1000)
SCALE_CASE(2000)
SCALE_CASE(4000)

#define BUILDING_CASE(n)                                                    \
    ATF_TEST_CASE(building_##n);                                            \
    ATF_TEST_CASE_HEAD(building_##n)                                        \
    {                                                                       \
        set_md_var("descr", "solves a building of " #n " floors");          \
        set_md_var("timeout", "3600");                                      \
    }                                                                       \
    ATF_TEST_CASE_BODY(building_##n) { building(n); }

BUILDING_CASE(1)
BUILDING_CASE(5)
BUILDING_CASE(20)

ATF_INIT_TEST_CASES(tcs)
{
    ATF_ADD_TEST_CASE(tcs, scale_10);
    ATF_ADD_TEST_CASE(tcs, scale_100);
    ATF_ADD_TEST_CASE(tcs, scale_1000);
    ATF_ADD_TEST_CASE(tcs, scale_2000);
    ATF_ADD_TEST_CASE(tcs, scale_4000);
    ATF_ADD_TEST_CASE(tcs, building_1);
    ATF_ADD_TEST_CASE(tcs, building_5);
    ATF_ADD_TEST_CASE(tcs, building_20);
}
