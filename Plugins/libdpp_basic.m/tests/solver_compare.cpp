// The two methods of the solver, dense and sparse, on the same generated
// drawings: they must find the same.
#include "drawings.h"

#include <atf-c++.hpp>

#include <dp/Error.h>
#include <dp/Serializer.h>
#include <dp/Solver.h>

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <map>
#include <set>
#include <sstream>

using namespace drawings;

namespace {

/// Points, lines and circles anywhere, and constraints between them that
/// hold, or nearly, or, for some drawings, cannot.
void sketch(Document &doc, unsigned seed)
{
    Dice dice(seed);
    std::vector<Id> points, lines, circles;
    const int n = 4 + dice.below(12);
    for (int i = 0; i < n; ++i)
        points.push_back(point(doc, dice.between(-100, 100),
                               dice.between(-100, 100)));
    auto any = [&](const std::vector<Id> &of) {
        return of[dice.below(int(of.size()))];
    };
    for (int i = 0; i + 1 < n; ++i)
        lines.push_back(
            add(doc, "line",
                {points[i], points[i > 0 && dice.chance(20) ? 0 : i + 1]}));
    for (int i = 0; i < 1 + n / 6; ++i)
        circles.push_back(add(doc, "circle", {any(points)}, json::object(),
                              {dice.between(5, 40)}));
    // Two of them, not twice the same: that says nothing, or cannot be.
    auto two = [&](const std::vector<Id> &of) {
        const int a = dice.below(int(of.size())),
                  b = dice.below(int(of.size()) - 1);
        return std::vector<Id>{of[a], of[b + (b >= a)]};
    };
    if (dice.chance(70))
        add(doc, "fixed", {points[0]},
            {{"x", doc.get(points[0]).params[0]},
             {"y", doc.get(points[0]).params[1]}});
    const int constraints = 2 + dice.below(2 * n);
    for (int made = 0; made < constraints; ++made)
        try {
            const double more =
                dice.chance(20) ? dice.between(-3, 3) : 0;
            switch (dice.below(10)) {
            case 0: add(doc, "horizontal", {any(lines)}); break;
            case 1: add(doc, "vertical", {any(lines)}); break;
            case 2:
            case 3: driving(doc, "length", {any(lines)}, more); break;
            case 4:
                driving(doc, "distance", two(points), more);
                break;
            case 5: {
                const Id p = any(points), l = any(lines);
                const auto &ends = doc.get(l).refs;
                if (ends[0].id != p && ends[1].id != p)
                    driving(doc, "distance", {p, l}, more);
                break;
            }
            case 6: add(doc, "parallel", two(lines)); break;
            case 7: add(doc, "orthogonal", two(lines)); break;
            case 8: driving(doc, "length", {any(circles)}, more); break;
            case 9:
                driving(doc, "dx", two(points), more);
                break;
            }
        } catch (const Error &) {
        } // not between those two
}

/// A plan with some constraints redundant, points off their place, and
/// for one in three a dimension that conflicts.
void house(Document &doc, unsigned seed)
{
    Dice dice(seed);
    Plan plan(doc, 1 + dice.below(4), 1 + dice.below(3), dice.chance(70));
    for (int k = dice.below(4); k > 0; --k)
        driving(doc, "length",
                {plan.lines[dice.below(int(plan.lines.size()))]});
    if (dice.chance(33))
        driving(doc, "length",
                {plan.lines[dice.below(int(plan.lines.size()))]}, 150);
    for (int k = dice.below(3); k > 0; --k) {
        // One dimension less, or changed.
        const Id id =
            plan.dimensions[dice.below(int(plan.dimensions.size()))];
        if (!doc.find(id))
            continue;
        if (dice.chance(50)) {
            doc.remove({id});
        } else {
            Feature f = doc.get(id);
            f.props["value"] = f.props["value"].get<double>() + 200;
            doc.replace(f);
        }
    }
    if (dice.chance(50))
        for (Id id : plan.points) {
            std::vector<double> p = doc.get(id).params;
            for (double &x : p)
                x += dice.between(-60, 60);
            doc.setParams(id, p);
        }
}

std::string found(const Document &doc, const SolveReport &r)
{
    std::map<Id, int> rank; // identifiers change with the time
    double far = 0;
    for (const auto &[id, f] : doc.features()) {
        rank.emplace(id, int(rank.size()));
        for (double x : f.params)
            far = std::max(far, std::abs(x));
    }
    std::ostringstream s;
    s << (r.converged ? "solved" : "failed") << " dof " << r.dof
      << " over";
    for (Id id : r.overConstraints)
        s << ' ' << rank[id] << doc.get(id).type;
    s << " determined";
    for (const auto &[id, state] : r.states)
        s << ' ' << int(state);
    if (far > 1e6)
        s << " far";
    return s.str();
}

#ifndef DP_OLD_SOLVER
/// All that is found on the geometry as it is.
std::string analysed(const Document &doc, const SolveOptions &opt)
{
    std::ostringstream s;
    s << found(doc, Solver::analyze(doc, opt)) << " blocking";
    std::map<Id, int> rank;
    for (const auto &[id, f] : doc.features())
        rank.emplace(id, int(rank.size()));
    for (const auto &[id, f] : doc.features())
        if (doc.typeOf(f).role(f) == Role::Constraint)
            if (auto by = Solver::blocking(doc, id, opt)) {
                s << ' ' << rank[id] << '(';
                for (Id o : *by)
                    s << ' ' << rank[o];
                s << " )";
            }
    return s.str();
}
#endif

/// Compares over many drawings. With DP_COMPARE_PRINT, prints what was
/// found instead, to compare two versions of the solver.
template <class Make> void compare(Make make, unsigned count, int mayPart)
{
    Registry registry;
    load(registry);
    int differ = 0, failed = 0, over = 0, apart = 0, frail = 0;
    for (unsigned seed = 1; seed <= count; ++seed) {
        Document drawing(registry);
        make(drawing, seed);
        if (std::getenv("DP_COMPARE_PRINT")) {
            try {
                const SolveReport r = Solver::solve(drawing);
                std::cout << seed << ' ' << found(drawing, r) << '\n';
            } catch (const Error &e) {
                std::cout << seed << ' ' << e.what() << '\n';
            }
            continue;
        }
#ifndef DP_OLD_SOLVER
        SolveOptions dense, sparse;
        dense.denseLimit = 1 << 30;
        sparse.denseLimit = 0;
        std::ostringstream why;
        Document a = drawing, b = drawing;
        SolveReport ra, rb;
        std::string ea, eb; // a step too far can make a line a point
        try {
            ra = Solver::solve(a, dense);
        } catch (const Error &e) {
            ea = e.what();
        }
        try {
            rb = Solver::solve(b, sparse);
        } catch (const Error &e) {
            eb = e.what();
        }
        if (!ea.empty() || !eb.empty()) {
            std::cout << "drawing " << seed << ": dense '" << ea
                      << "' sparse '" << eb << "'\n";
            continue;
        }
        if (ra.converged != rb.converged) {
            ++apart;
            std::cout << "drawing " << seed << ": only the "
                      << (ra.converged ? "dense" : "sparse")
                      << " method solves it\n";
        } else if (!ra.converged) {
            ++failed;
            // Given back as they were; the least-squares point it was
            // analysed at depends on the steps.
            for (const Document *d : {&a, &b})
                for (const auto &[id, f] : drawing.features())
                    if (d->get(id).params != f.params)
                        why << " moved " << id;
        }
        over += ra.converged && !ra.overConstraints.empty();
        // On the same geometry, the same analysis.
        for (Document *d : {&a, &b}) {
            const std::string x = analysed(*d, dense),
                              y = analysed(*d, sparse);
            if (x == y)
                continue;
            // Unless it hangs by a thread: the dense method alone finds
            // something else when everything moves by next to nothing.
            bool firm = true;
            for (unsigned k = 1; k <= 8 && firm; ++k) {
                Document moved = *d;
                Dice dice(k);
                for (const auto &[id, f] : d->features()) {
                    std::vector<double> p = f.params;
                    for (double &v : p)
                        v += dice.between(-1e-8, 1e-8);
                    if (!p.empty())
                        moved.setParams(id, p);
                }
                firm = analysed(moved, dense) == x;
            }
            if (firm)
                why << "\n  dense  " << x << "\n  sparse " << y;
            else
                ++frail;
        }
        if (!why.str().empty()) {
            ++differ;
            std::cout << "drawing " << seed << ":" << why.str() << '\n';
        }
#endif
    }
    std::cout << count << " drawings, " << failed << " that cannot hold, "
              << over << " with redundant constraints, " << differ
              << " that differ (" << frail
              << " more, on geometry too near degenerate to tell), "
              << apart << " that only one solves\n";
    ATF_REQUIRE_EQ(differ, 0);
    // Far from any solution, the least difference may lead elsewhere.
    ATF_REQUIRE(apart <= int(count) * mayPart / 100);
}

} // namespace

ATF_TEST_CASE(compare_plans);
ATF_TEST_CASE_HEAD(compare_plans)
{
    set_md_var("descr", "dense and sparse find the same in plans");
}
ATF_TEST_CASE_BODY(compare_plans) { compare(house, 150, 0); }

ATF_TEST_CASE(compare_sketches);
ATF_TEST_CASE_HEAD(compare_sketches)
{
    set_md_var("descr", "dense and sparse find the same in sketches");
}
ATF_TEST_CASE_BODY(compare_sketches) { compare(sketch, 1000, 2); }

ATF_INIT_TEST_CASES(tcs)
{
    ATF_ADD_TEST_CASE(tcs, compare_plans);
    ATF_ADD_TEST_CASE(tcs, compare_sketches);
}
