/// @file Solver.h
/// The constraint solver, part of the core.
#pragma once

#include <dp/Export.h>
#include <dp/Id.h>

#include <map>
#include <optional>
#include <set>
#include <vector>

namespace dp {

class Document;

/// How constrained a feature is.
enum class DofState {
    Under, ///< It can still move.
    Full,  ///< Fully constrained.
    Over   ///< Involved in redundant or conflicting constraints.
};

/// The name of a state, as used in JSON.
DP_API const char *dofStateName(DofState state);

/// Settings of a solve.
struct SolveOptions {
    int maxIterations = 50;   ///< Gauss-Newton iterations at most.
    double tolerance = 1e-9;  ///< Largest residual accepted.
    /// Features whose params stay as they are, such as one the user
    /// just moved: the rest of the drawing follows it. When holding them
    /// leaves the constraints unsatisfiable, they are released.
    std::set<Id> held;
    /// Single params held the same way, as (feature, param index): what
    /// a dimension does not measure, such as the center of a circle
    /// whose radius is set.
    std::set<std::pair<Id, std::size_t>> heldParams;
    /// Features that give way first, in order, such as the inputs of a
    /// constraint being created, last-given first. The geometry they are
    /// built on gives way with them.
    std::vector<Id> preferred;
    // @impl 0f87-6b29-6dfd-c45d
    /// Groups of linked constraints with up to this many variables and
    /// equations are solved with dense matrices, larger ones with sparse
    /// ones, whose cost grows about as the group does. The results are
    /// the same; the tests compare them.
    int denseLimit = 64;
};

/// What a solve found.
struct SolveReport {
    bool converged = true;      ///< Every equation is satisfied.
    int iterations = 0;         ///< Iterations made.
    double residual = 0;        ///< Largest residual at the end.
    int variables = 0;          ///< Solver variables.
    int equations = 0;          ///< Constraint equations.
    int dof = 0;                ///< Remaining degrees of freedom.
    std::map<Id, DofState> states;   ///< State of each feature.
    std::vector<Id> overConstraints; ///< Redundant or conflicting.
};

/// Solves the constraints of a document.
///
/// Constraints that share no geometry are in separate groups, each
/// solved and analysed by itself.
///
/// The variables are the params of active geometry, the equations those
/// of active constraints. Guides are never moved: their params are
/// constants of the solve.
///
/// What remains free is settled by priority: held features stay; then
/// the preferred features, then the newest, give way, as few as can
/// satisfy the constraints; the rest goes to the least displacement in
/// the drawing, weighted by FeatureType::displacementWeights. A solve
/// that does not converge leaves the geometry unchanged.
class DP_API Solver {
public:
    /// Solves, moving the geometry, and analyses the result.
    static SolveReport solve(Document &doc, const SolveOptions &opt = {});

    /// Analyses the current geometry without moving it.
    static SolveReport analyze(const Document &doc,
                               const SolveOptions &opt = {});

    // @impl 0f87-6b21-2140-d6f3
    /// Why a constraint does not hold on the current geometry: the
    /// constraints in conflict with it. Those that free it when any one
    /// of them is removed, if there are; else all those it depends on;
    /// else the others that do not hold either, which stop the solve.
    /// Nothing when it holds.
    static std::optional<std::vector<Id>>
    blocking(const Document &doc, Id constraint,
             const SolveOptions &opt = {});
};

} // namespace dp
