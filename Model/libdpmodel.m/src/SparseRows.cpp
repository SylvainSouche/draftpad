// The sparse algebra of the solver.
//
// Everything comes from one factorization, of N = J J' + e I: symmetric
// and positive, so that Cholesky needs no pivoting, and as sparse as the
// constraints are local. With e very small, J' N^-1 b is the least
// solution of J y = b, or the nearest to one. e N^-1 is all but the
// projection on the combinations of rows that cancel out: a row is
// redundant when it is in one, which the projection of a random vector
// shows for all rows at once. Likewise 1 - J' N^-1 J projects on the
// moves that the rows allow.
// @impl 0f87-6b29-6dfd-c45d
#include "SparseRows.h"

#include <Eigen/Dense>
#include <Eigen/SparseCholesky>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdint>
#include <map>

namespace dp {

namespace {

using Eigen::MatrixXd;
using Eigen::VectorXd;
using Cholesky =
    Eigen::SimplicialLDLT<SparseRows, Eigen::Lower, Eigen::AMDOrdering<int>>;
using OrderedCholesky =
    Eigen::SimplicialLDLT<SparseRows, Eigen::Lower,
                          Eigen::NaturalOrdering<int>>;

/// The regularization, for rows of length one.
constexpr double kSlight = 1e-13;
/// A pivot, the squared distance of a row from those before it: below,
/// the row depends on them. In between the two others, it is not sure.
constexpr double kDependent = 3e-9, kSureNot = 1e-7, kSure = 1e-11;
/// How large a matrix may still be analysed densely, when not sure.
constexpr int kDense = 400;
/// What is left of a random vector where it is projected out.
constexpr double kNone = 1e-6;

SparseRows normal(const SparseRows &j, double slight)
{
    SparseRows n = j * SparseRows(j.transpose());
    SparseRows one(n.rows(), n.cols());
    one.setIdentity();
    n += slight * one;
    return n;
}

/// Some rows of a matrix, in an order, each times a factor.
SparseRows pick(const SparseRows &j, const std::vector<int> &rows,
                const VectorXd &factor)
{
    std::vector<int> at(j.rows(), -1);
    for (std::size_t k = 0; k < rows.size(); ++k)
        at[rows[k]] = int(k);
    std::vector<Eigen::Triplet<double>> t;
    t.reserve(j.nonZeros());
    for (int c = 0; c < j.outerSize(); ++c)
        for (SparseRows::InnerIterator it(j, c); it; ++it)
            if (at[it.row()] >= 0)
                t.emplace_back(at[it.row()], c,
                               it.value() * factor[it.row()]);
    SparseRows out(rows.size(), j.cols());
    out.setFromTriplets(t.begin(), t.end());
    return out;
}

VectorXd lengths(const SparseRows &j)
{
    VectorXd s = VectorXd::Zero(j.rows());
    for (int c = 0; c < j.outerSize(); ++c)
        for (SparseRows::InnerIterator it(j, c); it; ++it)
            s[it.row()] += it.value() * it.value();
    return s.cwiseSqrt();
}

/// Numbers between 1/2 and 1 or their opposites, the same each time.
VectorXd scattered(int n, unsigned seed)
{
    VectorXd v(n);
    std::uint64_t s = seed;
    for (int i = 0; i < n; ++i) {
        s = s * 6364136223846793005ull + 1442695040888963407ull;
        const double u = double(s >> 34) / double(1ull << 30);
        v[i] = u < 0.5 ? u - 1 : u;
    }
    return v;
}

/// The projection on the combinations of rows that cancel out. Repeated:
/// what is only nearly one, in long chains, fades out.
template <class Factor> VectorXd cancelling(const Factor &f, VectorXd v)
{
    for (int k = 0; k < 3; ++k)
        v = kSlight * f.solve(v).eval();
    return v;
}

/// The rows that count, made of length one.
struct Firm {
    std::vector<int> rows, implied, none;
    VectorXd factor;
    SparseRows j;
    Cholesky factors;

    Firm(const SparseRows &all, const std::vector<bool> &isImplied)
    {
        const VectorXd size = lengths(all);
        factor = VectorXd::Zero(all.rows());
        // Less is the noise of differentiating what does not change.
        const double least =
            1e-8 * std::max(1.0, size.size() ? size.maxCoeff() : 0.0);
        for (int e = 0; e < all.rows(); ++e) {
            if (size[e] <= least) {
                if (!isImplied[e])
                    none.push_back(e);
                continue;
            }
            factor[e] = 1 / size[e];
            (isImplied[e] ? implied : rows).push_back(e);
        }
        j = pick(all, rows, factor);
        if (!rows.empty())
            factors.compute(normal(j, kSlight));
    }
};

} // namespace

VectorXd leastStep(const SparseRows &j, const VectorXd &b)
{
    const VectorXd size = lengths(j);
    std::vector<int> rows;
    for (int e = 0; e < j.rows(); ++e)
        if (size[e] > 0)
            rows.push_back(e);
    if (rows.empty())
        return VectorXd::Zero(j.cols());
    // The rows as they are: scaling them would change what is nearest
    // when they cannot all hold.
    const SparseRows some = pick(j, rows, VectorXd::Ones(j.rows()));
    VectorXd want(rows.size());
    for (std::size_t k = 0; k < rows.size(); ++k)
        want[k] = b[rows[k]];
    const double most = size.maxCoeff(), slight = 1e-13 * most * most;
    const SparseRows n = normal(some, slight);
    const Cholesky f(n);
    // What no move can give is taken out first: divided by the
    // regularization, it would drown the rest. Then refined, for the
    // rows that are short beside the longest.
    VectorXd y = VectorXd::Zero(j.cols());
    for (int k = 0; k < 6; ++k) {
        VectorXd left = want - some * y, never = left;
        for (int again = 0; again < 3; ++again)
            never = slight * f.solve(never).eval();
        const VectorXd more = some.transpose() * f.solve(left - never);
        y += more;
        if (more.norm() <= 1e-12 * y.norm())
            break;
    }
    return y;
}

std::optional<RowsFound> analyseRows(const SparseRows &j,
                                     const std::vector<bool> &implied)
{
    const int m = int(j.rows()), n = int(j.cols());
    RowsFound found;
    found.determined.assign(n, false);
    found.redundant.assign(m, false);
    const Firm firm(j, implied);
    for (int e : firm.none)
        found.redundant[e] = true;
    if (firm.rows.empty() && firm.implied.empty())
        return found;
    bool sure = true;
    auto depends = [&](double pivot) {
        sure = sure && (pivot < kSure || pivot > kSureNot);
        return pivot < kDependent;
    };
    int redundant = 0;
    const int count = int(firm.rows.size());
    if (count > 0) {
        const VectorXd d = firm.factors.vectorD();
        for (int k = 0; k < count; ++k)
            redundant += depends(d[k]);
    }
    found.rank = count - redundant;

    // The implied rows after the others: each counts when it does not
    // follow from those before it.
    std::vector<int> order;
    if (count > 0) {
        order.resize(count);
        const auto &p = firm.factors.permutationP().indices();
        for (int k = 0; k < count; ++k)
            order[p[k]] = firm.rows[k];
    }
    order.insert(order.end(), firm.implied.begin(), firm.implied.end());
    const SparseRows all = pick(j, order, firm.factor);
    OrderedCholesky ordered;
    if (!firm.implied.empty()) {
        ordered.compute(normal(all, kSlight));
        const VectorXd d = ordered.vectorD();
        for (int k = count; k < d.size(); ++k)
            found.rank += !depends(d[k]);
    }
    if (!sure && std::max(m, n) <= kDense)
        return std::nullopt;

    if (redundant > 0)
        for (unsigned seed : {1u, 2u}) {
            const VectorXd u =
                cancelling(firm.factors, scattered(count, seed));
            for (int k = 0; k < count; ++k)
                if (std::abs(u[k]) > kNone)
                    found.redundant[firm.rows[k]] = true;
        }
    std::vector<bool> moves(n, false);
    if (found.rank < n)
        for (unsigned seed : {3u, 4u}) {
            VectorXd v = scattered(n, seed);
            for (int k = 0; k < 3; ++k)
                v -= firm.implied.empty()
                         ? VectorXd(firm.j.transpose() *
                                    firm.factors.solve(firm.j * v).eval())
                         : VectorXd(all.transpose() *
                                    ordered.solve(all * v).eval());
            for (int i = 0; i < n; ++i)
                moves[i] = moves[i] || std::abs(v[i]) > kNone;
        }
    for (int i = 0; i < n; ++i)
        found.determined[i] = !moves[i];
    return found;
}

RowsBlocking
blockingRows(const SparseRows &j, const std::vector<bool> &implied,
             const std::vector<Id> &owners, Id constraint, const VectorXd &r)
{
    const Firm firm(j, implied);
    // One that nothing moves cannot hold, whatever the others.
    for (int e : firm.none)
        if (owners[e] == constraint &&
            std::abs(r[e]) > 1e-6 * r.lpNorm<Eigen::Infinity>())
            return {};
    const int count = int(firm.rows.size());
    VectorXd asked = VectorXd::Zero(count);
    std::map<Id, std::vector<int>> owned;
    for (int k = 0; k < count; ++k) {
        const Id owner = owners[firm.rows[k]];
        if (owner == constraint)
            asked[k] = r[firm.rows[k]] * firm.factor[firm.rows[k]];
        else
            owned[owner].push_back(k);
    }
    if (count == 0)
        return {true, false, {}};
    if (std::max(j.rows(), j.cols()) <= kDense) {
        const VectorXd d = firm.factors.vectorD();
        for (double pivot : d)
            if (pivot >= kSure && pivot <= kSureNot)
                return {false, true, {}};
    }
    // What the constraint asks that the dependencies do not allow.
    const VectorXd wrong = cancelling(firm.factors, asked);
    const double size = std::sqrt(std::max(0.0, asked.dot(wrong)));
    if (size <= 1e-6 * r.lpNorm<Eigen::Infinity>())
        return {true, false, {}};
    std::vector<Id> alone, linked;
    for (const auto &[owner, own] : owned) {
        bool tied = false;
        for (int k : own)
            tied = tied || std::abs(wrong[k]) > 1e-6 * size;
        if (!tied)
            continue;
        linked.push_back(owner);
        if (linked.size() > 500)
            continue; // too many to try each
        // Without its rows, is the constraint free? It is when they take
        // all of what is wrong.
        const int c = int(own.size());
        MatrixXd g(c, c);
        VectorXd b(c);
        for (int a = 0; a < c; ++a) {
            const VectorXd col =
                cancelling(firm.factors, VectorXd::Unit(count, own[a]));
            for (int k = 0; k < c; ++k)
                g(k, a) = col[own[k]];
            b[a] = wrong[own[a]];
        }
        Eigen::CompleteOrthogonalDecomposition<MatrixXd> cod;
        cod.setThreshold(1e-12);
        cod.compute(g);
        if (size * size - b.dot(cod.solve(b)) <= 1e-10 * size * size)
            alone.push_back(owner);
    }
    return {true, true, alone.empty() ? linked : alone};
}

} // namespace dp
