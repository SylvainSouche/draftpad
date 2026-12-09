/// @file Solver.h
/// The constraint solver, part of the core.
#pragma once

#include <dp/Export.h>
#include <dp/Id.h>

#include <map>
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
/// The variables are the params of active geometry, the equations those
/// of active constraints. Guides are never moved: their params are
/// constants of the solve. Each step is the minimum-norm
/// Gauss-Newton step, so an under-constrained drawing moves as little as
/// it can. A solve that does not converge leaves the geometry unchanged.
class DP_API Solver {
public:
    /// Solves, moving the geometry, and analyses the result.
    static SolveReport solve(Document &doc, const SolveOptions &opt = {});

    /// Analyses the current geometry without moving it.
    static SolveReport analyze(const Document &doc,
                               const SolveOptions &opt = {});

private:
    static SolveReport solveOnce(Document &doc, const SolveOptions &opt,
                                 const std::set<Id> &held);
};

} // namespace dp
