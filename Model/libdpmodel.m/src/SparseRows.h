/// @file SparseRows.h
/// The algebra of large groups of constraints: the Jacobian as a sparse
/// matrix, a row per equation, a column per variable.
#pragma once

#include <dp/Id.h>

#include <Eigen/Sparse>

#include <optional>
#include <vector>

namespace dp {

using SparseRows = Eigen::SparseMatrix<double>;

/// The least y that satisfies J y = b as well as can be.
Eigen::VectorXd leastStep(const SparseRows &j, const Eigen::VectorXd &b);

/// What the rows of a Jacobian determine.
struct RowsFound {
    int rank = 0;
    std::vector<bool> determined; ///< By column: no freedom left.
    std::vector<bool> redundant;  ///< By row: it depends on others.
};

/// Analyses the rows. Those marked implied do not count when they follow
/// from the others. Nothing when it cannot tell for sure and the matrix
/// is small enough for a dense analysis.
std::optional<RowsFound> analyseRows(const SparseRows &j,
                                     const std::vector<bool> &implied);

/// The owners of the rows that keep a constraint from its value, r being
/// the residuals (see Solver::blocking).
struct RowsBlocking {
    bool sure = true;       ///< False: see analyseRows.
    bool depends = true;    ///< False: the constraint depends on none.
    std::vector<Id> owners;
};
RowsBlocking
blockingRows(const SparseRows &j, const std::vector<bool> &implied,
             const std::vector<Id> &owners, Id constraint,
             const Eigen::VectorXd &r);

} // namespace dp
