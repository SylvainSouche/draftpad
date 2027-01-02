// The constraint solver: groups of equations that share no variable are
// solved each by itself, by Newton steps of least movement, then analysed.
#include <dp/Document.h>
#include <dp/Error.h>
#include <dp/Evaluator.h>
#include <dp/FeatureType.h>
#include <dp/Solver.h>

#include "SparseRows.h"

#include <Eigen/Dense>
#include <Eigen/SVD>

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <numeric>
#include <optional>
#include <set>
#include <unordered_map>

namespace dp {

const char *dofStateName(DofState state)
{
    switch (state) {
    case DofState::Under:
        return "under";
    case DofState::Full:
        return "full";
    case DofState::Over:
        return "over";
    }
    return "unknown";
}

namespace {

using Eigen::MatrixXd;
using Eigen::VectorXd;

// @impl 0f87-6b19-76fd-6e93
/// What the solver never moves besides guides: construction entities,
/// and the geometry they are built on.
std::set<Id> fixedByConstruction(const Document &doc)
{
    std::set<Id> fixed;
    std::vector<Id> stack;
    for (const auto &[id, f] : doc.features())
        if (f.construction)
            stack.push_back(id);
    while (!stack.empty()) {
        Id id = stack.back();
        stack.pop_back();
        const Feature *f = doc.find(id);
        if (!f || !fixed.insert(id).second)
            continue;
        for (const Ref &r : f->refs)
            if (r.id != 0)
                stack.push_back(r.id);
    }
    return fixed;
}

/// The signed distance from a point to a line or circle.
double offCurve(Vec2 p, const Ref &curve, const Evaluator &ev)
{
    if (ev.shape(curve) == Shape::Line) {
        Line l = ev.line(curve);
        Vec2 d = l.q - l.p;
        double n = d.norm();
        return n < 1e-12 ? (p - l.p).norm() : d.cross(p - l.p) / n;
    }
    Circle c = ev.circle(curve);
    return (p - c.center).norm() - c.radius;
}

/// The rows the anchors of a feature add: one per curve, two per vertex.
int anchorRows(const Feature &f, const Evaluator &ev)
{
    int n = 0;
    for (const Ref &a : f.anchors)
        n += ev.shape(a) == Shape::Point ? 2 : 1;
    return n;
}

/// What evaluating a feature reads: its inputs, theirs, and what types
/// say they depend on besides (FeatureType::dependencies). An anchor is
/// no part of it: a point has its own place, and an equation keeps it on
/// its curves.
class Reads {
public:
    Reads(const Document &doc, const Evaluator &ev) : doc_(doc), ev_(ev) {}

    void add(Id id, std::set<Id> &out) const
    {
        std::vector<Id> stack{id};
        while (!stack.empty()) {
            const Id at = stack.back();
            stack.pop_back();
            const Feature *f = at ? doc_.find(at) : nullptr;
            if (!f || !out.insert(at).second)
                continue;
            for (const Ref &r : f->refs)
                stack.push_back(r.id);
            for (Id d : doc_.typeOf(*f).dependencies(*f, ev_))
                stack.push_back(d);
        }
    }

private:
    const Document &doc_;
    const Evaluator &ev_;
};

/// The equations of a document over its variables. Evaluating moves
/// the document's params, so the problem works on a document it may
/// change; what differentiates restores every value it touched.
class Problem {
public:
    /// The equations of one feature, a constraint or an anchored point.
    struct Equations {
        Id id;
        int row, count;        ///< Its rows: the first, how many.
        std::vector<int> vars; ///< The variables they depend on.
    };

    /// The problem over every active geometry.
    explicit Problem(Document &doc) : doc_(doc), start_(doc)
    {
        const Evaluator &ev = start_;
        // An inactive feature, such as the source of a cut, still shapes
        // the active features built on it: its params stay variables.
        std::set<Id> used;
        std::vector<Id> stack;
        for (const auto &[id, f] : doc.features())
            if (f.active)
                stack.push_back(id);
        while (!stack.empty()) {
            Id id = stack.back();
            stack.pop_back();
            const Feature *f = doc.find(id);
            if (!f || !used.insert(id).second)
                continue;
            for (const Ref &r : f->refs)
                stack.push_back(r.id);
            for (const Ref &r : f->anchors)
                stack.push_back(r.id);
        }
        const std::set<Id> fixed = fixedByConstruction(doc);
        std::unordered_map<Id, std::pair<int, int>> own; // its variables
        for (const auto &[id, f] : doc.features()) {
            if (!used.count(id))
                continue;
            const FeatureType &t = doc.typeOf(f);
            // @impl 0f87-6b19-6a10-24bd
            // Guides are inputs only: the solver never moves them.
            if (t.role(f) == Role::Geometry && !fixed.count(id) &&
                !f.params.empty()) {
                std::vector<double> w = t.displacementWeights(f, ev);
                own[id] = {n(), int(f.params.size())};
                for (std::size_t k = 0; k < f.params.size(); ++k) {
                    vars_.push_back({id, k});
                    weights_.push_back(std::max(w[k], 1e-9));
                }
            }
            // @impl 0f87-6b19-72c5-acc8
            // An anchor acts as the equivalent point-on-curve equation.
            int mine = f.active ? t.equationCount(f, ev) : 0;
            int rows = f.active ? mine + anchorRows(f, ev) : 0;
            if (rows > 0) {
                int implied = mine > 0 ? t.impliedEquations(f, ev) : 0;
                for (int e = 0; e < rows; ++e) {
                    implied_.push_back(e >= mine - implied && e < mine);
                    owner_.push_back(id);
                }
                eqs_.push_back({id, m_, rows, {}});
                m_ += rows;
            }
        }
        // @impl 0f87-6b29-6dfd-c45d
        const Reads reads(doc, ev);
        for (Equations &q : eqs_) {
            std::set<Id> read;
            reads.add(q.id, read);
            for (const Ref &a : doc.get(q.id).anchors)
                reads.add(a.id, read);
            for (Id id : read)
                if (auto it = own.find(id); it != own.end())
                    for (int k = 0; k < it->second.second; ++k)
                        q.vars.push_back(it->second.first + k);
        }
    }

    int n() const { return static_cast<int>(vars_.size()); }
    int m() const { return m_; }
    const std::vector<Equations> &equations() const { return eqs_; }

    /// The feature owning variable i, and which of its params it is.
    const std::pair<Id, std::size_t> &var(int i) const { return vars_[i]; }
    /// How much moving a variable by one unit displaces the drawing.
    double weight(int i) const { return weights_[i]; }
    /// Whether equation row e may follow from the others.
    bool implied(int e) const { return implied_[e]; }
    /// The constraint owning equation row e.
    Id eqOwner(int e) const { return owner_[e]; }

    double value(int i) const
    {
        return doc_.get(vars_[i].first).params[vars_[i].second];
    }

    void set(int i, double value)
    {
        auto [id, k] = vars_[i];
        std::vector<double> p = doc_.get(id).params;
        p[k] = value;
        doc_.setParams(id, p);
    }

    /// The residuals of one feature's equations.
    void residuals(const Equations &q, const Evaluator &ev,
                   double *out) const
    {
        const Feature &f = doc_.get(q.id);
        int k = q.count - anchorRows(f, ev);
        if (k > 0)
            doc_.typeOf(f).residuals(f, ev, out);
        for (const Ref &a : f.anchors) {
            Vec2 p = ev.point(Ref{q.id, {}});
            if (ev.shape(a) == Shape::Point) {
                Vec2 d = p - ev.point(a);
                out[k++] = d.x;
                out[k++] = d.y;
            } else {
                out[k++] = offCurve(p, a, ev);
            }
        }
    }

    /// An evaluator of the geometry as it is now. What is near what is
    /// taken as it was when the problem was made, as its dependencies
    /// are: once things have moved, another problem must agree.
    Evaluator now() const { return Evaluator(doc_, start_); }

private:
    Document &doc_;
    Evaluator start_;
    std::vector<std::pair<Id, std::size_t>> vars_;
    std::vector<double> weights_;
    std::vector<Equations> eqs_;
    std::vector<bool> implied_;
    std::vector<Id> owner_;
    int m_ = 0;
};

double maxAbs(const VectorXd &v)
{
    return v.size() ? v.lpNorm<Eigen::Infinity>() : 0.0;
}

// @impl 0f87-6b29-6dfd-c45d
/// A part of a problem that can be solved by itself: some equations,
/// and the variables of theirs that may move.
class Part {
public:
    Part(Problem &p, std::vector<int> equations, std::vector<int> vars)
        : p_(p), eqs_(std::move(equations)), vars_(std::move(vars)),
          touches_(vars_.size())
    {
        std::unordered_map<int, int> at;
        for (int i = 0; i < n(); ++i)
            at[vars_[i]] = i;
        for (int e : eqs_) {
            const Problem::Equations &q = p_.equations()[e];
            bool moves = false;
            for (int v : q.vars)
                if (auto it = at.find(v); it != at.end()) {
                    touches_[it->second].push_back(int(rowOf_.size()));
                    moves = true;
                }
            moves_.push_back(moves);
            rowOf_.push_back(m_);
            for (int k = 0; k < q.count; ++k)
                rows_.push_back(q.row + k);
            m_ += q.count;
        }
    }

    int n() const { return static_cast<int>(vars_.size()); }
    int m() const { return m_; }
    /// The problem's variable, and row, at a place here.
    int var(int i) const { return vars_[i]; }
    int row(int e) const { return rows_[e]; }

    VectorXd x() const
    {
        VectorXd v(n());
        for (int i = 0; i < n(); ++i)
            v[i] = p_.value(vars_[i]);
        return v;
    }
    void set(const VectorXd &v)
    {
        for (int i = 0; i < n(); ++i)
            p_.set(vars_[i], v[i]);
    }
    VectorXd weights() const
    {
        VectorXd w(n());
        for (int i = 0; i < n(); ++i)
            w[i] = p_.weight(vars_[i]);
        return w;
    }

    VectorXd residuals() const
    {
        VectorXd r(m_);
        const Evaluator ev = p_.now();
        for (std::size_t q = 0; q < eqs_.size(); ++q)
            p_.residuals(p_.equations()[eqs_[q]], ev, r.data() + rowOf_[q]);
        return r;
    }

    /// Whether an equation that does not hold has nothing here that
    /// moves it.
    bool stuck(const VectorXd &r, double tolerance) const
    {
        for (std::size_t q = 0; q < eqs_.size(); ++q)
            if (!moves_[q])
                for (int k = 0; k < p_.equations()[eqs_[q]].count; ++k)
                    if (std::abs(r[rowOf_[q] + k]) > tolerance)
                        return true;
        return false;
    }

    /// The Jacobian, by central differences: of each variable, only the
    /// equations that depend on it.
    SparseRows jacobian()
    {
        std::vector<Eigen::Triplet<double>> t;
        std::vector<double> plus, minus;
        for (int i = 0; i < n(); ++i) {
            const double x = p_.value(vars_[i]);
            const double h = 1e-7 * std::max(1.0, std::abs(x));
            auto at = [&](double value, std::vector<double> &out) {
                p_.set(vars_[i], value);
                out.clear();
                const Evaluator ev = p_.now();
                for (int q : touches_[i]) {
                    const auto &e = p_.equations()[eqs_[q]];
                    out.resize(out.size() + e.count);
                    p_.residuals(e, ev, out.data() + out.size() - e.count);
                }
            };
            at(x + h, plus);
            at(x - h, minus);
            p_.set(vars_[i], x);
            std::size_t k = 0;
            for (int q : touches_[i])
                for (int c = 0; c < p_.equations()[eqs_[q]].count; ++c, ++k)
                    if (const double d = (plus[k] - minus[k]) / (2 * h);
                        d != 0)
                        t.emplace_back(rowOf_[q] + c, i, d);
        }
        SparseRows j(m_, n());
        j.setFromTriplets(t.begin(), t.end());
        return j;
    }

    bool implied(int e) const { return p_.implied(rows_[e]); }
    Id eqOwner(int e) const { return p_.eqOwner(rows_[e]); }

private:
    Problem &p_;
    std::vector<int> eqs_, vars_;
    std::vector<std::vector<int>> touches_; // equations, by variable
    std::vector<int> rowOf_, rows_;
    std::vector<bool> moves_;
    int m_ = 0;
};

// @impl 0f87-6b29-6dfd-c45d
/// The groups of a problem: equations linked through the variables they
/// share, with those. Equations with no variable are each a group;
/// variables with no equation are in none.
std::vector<std::pair<std::vector<int>, std::vector<int>>>
groupsOf(const Problem &p)
{
    std::vector<int> up(p.n());
    std::iota(up.begin(), up.end(), 0);
    auto root = [&](int i) {
        while (up[i] != i)
            i = up[i] = up[up[i]];
        return i;
    };
    const auto &eqs = p.equations();
    for (const auto &q : eqs)
        for (int v : q.vars)
            up[root(v)] = root(q.vars[0]);
    std::vector<std::pair<std::vector<int>, std::vector<int>>> groups;
    std::vector<int> group(p.n(), -1);
    for (std::size_t e = 0; e < eqs.size(); ++e) {
        int g = eqs[e].vars.empty() ? -1 : group[root(eqs[e].vars[0])];
        if (g < 0) {
            g = int(groups.size());
            groups.emplace_back();
            if (!eqs[e].vars.empty())
                group[root(eqs[e].vars[0])] = g;
        }
        groups[g].first.push_back(int(e));
    }
    for (int i = 0; i < p.n(); ++i)
        if (const int g = group[root(i)]; g >= 0)
            groups[g].second.push_back(i);
    return groups;
}

// @impl 0f87-6b21-165f-64bc
/// The equation rows to analyse: all but the implied ones that follow
/// from the rest, which are no over-constraint.
std::vector<int> independentRows(const Part &p, const MatrixXd &j)
{
    std::vector<int> rows, implied;
    for (int e = 0; e < p.m(); ++e)
        (p.implied(e) ? implied : rows).push_back(e);
    if (implied.empty())
        return rows;
    // An orthonormal basis of what the rows kept so far determine.
    std::vector<VectorXd> basis;
    if (!rows.empty()) {
        MatrixXd firm(rows.size(), p.n());
        for (std::size_t k = 0; k < rows.size(); ++k)
            firm.row(k) = j.row(rows[k]);
        Eigen::BDCSVD<MatrixXd> svd(firm, Eigen::ComputeThinU |
                                              Eigen::ComputeThinV);
        const VectorXd &sv = svd.singularValues();
        for (int k = 0; k < sv.size(); ++k)
            if (sv[k] > 1e-8 * std::max(1.0, sv[0]))
                basis.push_back(svd.matrixV().col(k));
    }
    for (int e : implied) {
        VectorXd left = j.row(e).transpose();
        const double size = left.norm();
        for (const VectorXd &b : basis)
            left -= b.dot(left) * b;
        // Above the noise of differences taken numerically.
        if (left.norm() <= 1e-6 * size || size == 0)
            continue;
        rows.push_back(e);
        basis.push_back(left.normalized());
    }
    std::sort(rows.begin(), rows.end());
    return rows;
}

/// What the equations of a part determine.
struct Found {
    int rank = 0;
    std::vector<bool> determined; ///< By variable.
    std::vector<bool> redundant;  ///< By row: it depends on others.
};

Found analysePart(Part &p, const SolveOptions &opt)
{
    const SparseRows j = p.jacobian();
    Found found;
    // @impl 0f87-6b29-6dfd-c45d
    if (std::max(p.n(), p.m()) > opt.denseLimit) {
        std::vector<bool> implied(p.m());
        for (int e = 0; e < p.m(); ++e)
            implied[e] = p.implied(e);
        VectorXd w = p.weights();
        if (auto a = analyseRows(j * w.cwiseInverse().asDiagonal(), implied)) {
            found.rank = a->rank;
            found.determined = std::move(a->determined);
            found.redundant = std::move(a->redundant);
            return found;
        }
    }
    const MatrixXd all(j);
    found.determined.assign(p.n(), false);
    found.redundant.assign(p.m(), false);
    if (p.n() == 0) { // nothing moves: they are redundant
        for (int e = 0; e < p.m(); ++e)
            found.redundant[e] = !p.implied(e);
        return found;
    }
    const std::vector<int> rows = independentRows(p, all);
    const int m = static_cast<int>(rows.size());
    if (m == 0)
        return found;
    MatrixXd kept(m, p.n());
    for (int e = 0; e < m; ++e)
        kept.row(e) = all.row(rows[e]);
    Eigen::BDCSVD<MatrixXd> svd(kept, Eigen::ComputeFullU |
                                          Eigen::ComputeFullV);
    const VectorXd &sv = svd.singularValues();
    const double cut = 1e-8 * std::max(1.0, sv.size() ? sv[0] : 0.0);
    int rank = 0;
    while (rank < sv.size() && sv[rank] > cut)
        ++rank;
    found.rank = rank;
    // The null spaces are the last columns, and may have none.
    const MatrixXd &v = svd.matrixV(), &u = svd.matrixU();
    for (int i = 0; i < p.n(); ++i)
        found.determined[i] = v.row(i).tail(p.n() - rank).norm() < 1e-6;
    for (int e = 0; e < m; ++e)
        found.redundant[rows[e]] = u.row(e).tail(m - rank).norm() > 1e-6;
    return found;
}

// @impl 0f87-6b19-659a-32d5
void analyse(Problem &p, const Document &doc, const SolveOptions &opt,
             SolveReport &report)
{
    report.variables = p.n();
    report.equations = p.m();
    report.dof = p.n();
    std::vector<bool> determined(p.n(), false);
    std::set<Id> over;
    double worst = 0;
    std::vector<Id> unsatisfied;
    for (auto &[equations, vars] : groupsOf(p)) {
        Part part(p, equations, vars);
        const VectorXd r = part.residuals();
        worst = std::max(worst, maxAbs(r));
        for (int e = 0; e < part.m(); ++e)
            if (std::abs(r[e]) > opt.tolerance)
                unsatisfied.push_back(part.eqOwner(e));
        if (p.n() == 0)
            continue;
        const Found found = analysePart(part, opt);
        report.dof -= found.rank;
        for (int i = 0; i < part.n(); ++i)
            determined[part.var(i)] = found.determined[i];
        for (int e = 0; e < part.m(); ++e)
            if (found.redundant[e])
                over.insert(part.eqOwner(e));
    }
    report.residual = worst;
    report.converged = worst <= opt.tolerance;
    over.insert(unsatisfied.begin(), unsatisfied.end());
    report.overConstraints.assign(over.begin(), over.end());

    std::map<Id, bool> ownFull;
    for (int i = 0; i < p.n(); ++i) {
        auto [it, fresh] = ownFull.emplace(p.var(i).first, true);
        it->second = it->second && determined[i];
    }
    std::set<Id> overGeometry;
    for (Id c : over)
        for (const Ref &r : doc.get(c).refs)
            if (r.id != 0)
                overGeometry.insert(r.id);

    std::map<Id, DofState> &states = report.states;
    std::set<Id> visiting;
    std::function<DofState(Id)> state = [&](Id id) -> DofState {
        if (auto it = states.find(id); it != states.end())
            return it->second;
        if (!visiting.insert(id).second)
            return DofState::Under; // a cycle cannot be determined
        const Feature &f = doc.get(id);
        Role role = doc.typeOf(f).role(f);
        bool geometry = role == Role::Geometry || role == Role::Guide;
        bool full = !ownFull.count(id) || ownFull[id];
        bool anyOver = false;
        std::vector<Ref> inputs = f.refs;
        inputs.insert(inputs.end(), f.anchors.begin(), f.anchors.end());
        for (const Ref &r : inputs) {
            if (r.id == 0)
                continue;
            DofState s = state(r.id);
            full = full && s == DofState::Full;
            anyOver = anyOver || s == DofState::Over;
        }
        DofState s = full ? DofState::Full : DofState::Under;
        if (over.count(id) || overGeometry.count(id) ||
            (geometry && anyOver))
            s = DofState::Over;
        states[id] = s;
        return s;
    };
    for (const auto &[id, f] : doc.features())
        if (f.active)
            state(id);
}

/// The geometry features with solver variables, in the order they give
/// way: the preferred ones first, then the newest.
std::vector<Id> moveOrder(const Document &doc, const SolveOptions &opt,
                          bool hold)
{
    std::vector<Id> order;
    std::set<Id> seen = fixedByConstruction(doc);
    auto movable = [&](Id id) {
        const Feature *f = doc.find(id);
        return f && !f->params.empty() &&
               doc.typeOf(*f).role(*f) == Role::Geometry &&
               !(hold && opt.held.count(id));
    };
    // A preferred feature gives way through what it is built on, last
    // input first: a line through its end point, then its start point.
    std::function<void(Id)> prefer = [&](Id id) {
        const Feature *f = doc.find(id);
        if (!f || seen.count(id))
            return;
        if (movable(id) && seen.insert(id).second)
            order.push_back(id);
        for (auto r = f->refs.rbegin(); r != f->refs.rend(); ++r)
            if (r->id != 0)
                prefer(r->id);
        // An anonymous point stands for what it is kept on, such as the
        // vertex of a circle: that gives way next.
        if (f->anonymous)
            for (const Ref &a : f->anchors)
                if (a.id != 0)
                    prefer(a.id);
    };
    for (Id id : opt.preferred)
        prefer(id);
    const auto &features = doc.features();
    for (auto it = features.rbegin(); it != features.rend(); ++it)
        if (movable(it->first) && seen.insert(it->first).second)
            order.push_back(it->first);
    return order;
}

// @impl 0f87-6b19-6d53-fe35
/// Moves a part until its equations hold; whether they do. Steps of
/// least weighted displacement: with W the displacement weights, the
/// minimum-norm solution of (J W^-1) y = -r, x = W^-1 y.
bool solvePart(Part &p, const SolveOptions &opt, int &iterations)
{
    VectorXd r = p.residuals();
    const VectorXd w = p.weights();
    while (maxAbs(r) > opt.tolerance && iterations < opt.maxIterations &&
           p.n() > 0) {
        ++iterations;
        const SparseRows j = p.jacobian() * w.cwiseInverse().asDiagonal();
        VectorXd y;
        if (std::max(p.n(), p.m()) > opt.denseLimit) {
            y = leastStep(j, -r);
        } else {
            const MatrixXd dense(j);
            Eigen::CompleteOrthogonalDecomposition<MatrixXd> cod(dense);
            y = cod.solve(-r);
        }
        const VectorXd dx = y.cwiseQuotient(w), x = p.x();
        double before = r.squaredNorm();
        bool improved = false;
        for (double step = 1; step > 1e-4; step /= 2) {
            p.set(x + step * dx);
            VectorXd trial;
            try {
                trial = p.residuals();
            } catch (const Error &) {
                continue; // too far: a line has become a point
            }
            if (trial.squaredNorm() < before) {
                r = trial;
                improved = true;
                break;
            }
        }
        if (!improved) {
            p.set(x);
            break;
        }
    }
    return maxAbs(r) <= opt.tolerance;
}

/// Solves a group by moving the fewest of its features that can give
/// way, newest first: older geometry stays where it is while the
/// constraints allow it. Gives it back unchanged when nothing does.
bool solveGroup(Problem &p, const std::vector<int> &equations,
                const std::vector<int> &vars,
                const std::vector<Id> orders[2], const SolveOptions &opt,
                int &iterations)
{
    std::unordered_map<Id, std::vector<int>> mine;
    for (int v : vars)
        mine[p.var(v).first].push_back(v);
    for (bool hold : {true, false}) {
        if (!hold && opt.held.empty() && opt.heldParams.empty())
            break;
        std::vector<Id> order;
        for (Id id : orders[hold ? 0 : 1])
            if (mine.count(id))
                order.push_back(id);
        std::size_t k = std::min<std::size_t>(1, order.size());
        for (;;) {
            std::vector<int> free;
            for (std::size_t i = 0; i < k; ++i)
                for (int v : mine[order[i]])
                    if (!hold || !opt.heldParams.count(p.var(v)))
                        free.push_back(v);
            std::sort(free.begin(), free.end());
            Part part(p, equations, free);
            const VectorXd x = part.x();
            int made = 0;
            if (!part.stuck(part.residuals(), opt.tolerance) &&
                solvePart(part, opt, made)) {
                iterations += made;
                return true;
            }
            part.set(x);
            if (k == order.size())
                break;
            k = std::min(order.size(), 2 * k);
        }
    }
    return false;
}

/// Which owners of equations free a constraint: those without which
/// what is wrong with it is allowed, by themselves; else those that have
/// a part in it. `ties` are the dependencies between the equations, one a
/// column; `wrong`, what the constraint asks that they do not allow.
std::vector<Id> freeing(const MatrixXd &ties, const VectorXd &wrong,
                        const std::map<Id, std::vector<int>> &owned,
                        Id constraint)
{
    const double size = wrong.norm();
    std::vector<Id> alone, linked;
    for (const auto &[owner, own] : owned) {
        if (owner == constraint)
            continue;
        // Without this constraint's rows, the dependencies left are
        // those orthogonal to them: it frees the value if it takes all
        // of what is wrong.
        VectorXd left = wrong;
        bool tied = false;
        std::vector<VectorXd> basis;
        for (int e : own) {
            VectorXd row = ties.row(e).transpose();
            tied = tied || std::abs(row.dot(wrong)) > 1e-6 * size;
            for (const VectorXd &b : basis)
                row -= b.dot(row) * b;
            if (row.norm() <= 1e-6)
                continue;
            basis.push_back(row.normalized());
            left -= basis.back().dot(left) * basis.back();
        }
        if (left.norm() <= 1e-5 * size)
            alone.push_back(owner);
        else if (tied)
            linked.push_back(owner);
    }
    return alone.empty() ? linked : alone;
}

} // namespace

// @impl 0f87-6b19-659a-32d5
SolveReport Solver::solve(Document &doc, const SolveOptions &opt)
{
    std::unique_ptr<Problem> p;
    std::vector<double> before;
    int iterations = 0;
    std::vector<Id> orders[2];
    bool solved = true;
    // Until nothing moves: seldom more than once, but when something
    // moved to where other equations depend on it, such as a wall now
    // against another.
    for (int round = 0; round < 4; ++round) {
        p = std::make_unique<Problem>(doc);
        if (round == 0)
            for (int i = 0; i < p->n(); ++i)
                before.push_back(p->value(i));
        bool moved = false;
        solved = true;
        for (auto &[equations, vars] : groupsOf(*p)) {
            Part all(*p, equations, vars);
            if (maxAbs(all.residuals()) <= opt.tolerance)
                continue;
            if (orders[0].empty() && orders[1].empty())
                for (bool hold : {true, false})
                    orders[hold ? 0 : 1] = moveOrder(doc, opt, hold);
            moved = true;
            if (solveGroup(*p, equations, vars, orders, opt, iterations))
                continue;
            // @impl 0f87-6b19-6d53-fe35
            // Unsatisfiable: analysed at its least-squares point, so
            // that the conflict shows, then given back unchanged.
            solved = false;
            solvePart(all, opt, iterations);
        }
        if (!moved || !solved)
            break;
        if (round == 3) // to be judged as it is
            p = std::make_unique<Problem>(doc);
    }
    SolveReport report;
    analyse(*p, doc, opt, report);
    report.iterations = iterations;
    if (!report.converged)
        for (int i = 0; i < p->n(); ++i)
            p->set(i, before[i]);
    return report;
}

SolveReport Solver::analyze(const Document &doc, const SolveOptions &opt)
{
    // Analysis perturbs values to differentiate, and puts them back.
    Problem p(const_cast<Document &>(doc));
    SolveReport report;
    analyse(p, doc, opt, report);
    return report;
}

// @impl 0f87-6b21-2140-d6f3
std::optional<std::vector<Id>>
Solver::blocking(const Document &doc, Id constraint, const SolveOptions &opt)
{
    Problem p(const_cast<Document &>(doc)); // puts back, as above
    std::set<Id> unsatisfied;
    std::unique_ptr<Part> group;
    for (auto &[equations, vars] : groupsOf(p)) {
        auto part = std::make_unique<Part>(p, equations, vars);
        const VectorXd r = part->residuals();
        bool its = false;
        for (int e = 0; e < part->m(); ++e) {
            its = its || part->eqOwner(e) == constraint;
            if (std::abs(r[e]) > opt.tolerance)
                unsatisfied.insert(part->eqOwner(e));
        }
        if (its)
            group = std::move(part);
    }
    if (!unsatisfied.count(constraint))
        return std::nullopt;
    unsatisfied.erase(constraint);
    const std::vector<Id> others(unsatisfied.begin(), unsatisfied.end());
    if (group->n() == 0)
        return others;

    const VectorXd r = group->residuals();
    const SparseRows sparse = group->jacobian();
    // @impl 0f87-6b29-6dfd-c45d
    if (std::max(group->n(), group->m()) > opt.denseLimit) {
        std::vector<Id> owners(group->m());
        std::vector<bool> implied(group->m());
        for (int e = 0; e < group->m(); ++e) {
            owners[e] = group->eqOwner(e);
            implied[e] = group->implied(e);
        }
        const auto found = blockingRows(
            sparse * group->weights().cwiseInverse().asDiagonal(), implied,
            owners, constraint, r);
        if (found.sure)
            return found.depends ? found.owners : others;
    }
    const MatrixXd all(sparse);
    const std::vector<int> rows = independentRows(*group, all);
    const int m = static_cast<int>(rows.size());
    // Each of length one, so that an angle weighs what a length does,
    // whatever the unit; but those that nothing moves.
    MatrixXd j(m, group->n());
    VectorXd lengths = VectorXd::Ones(m);
    const double least =
        1e-8 * std::max(1.0, all.rowwise().norm().maxCoeff());
    for (int e = 0; e < m; ++e) {
        j.row(e) = all.row(rows[e]);
        if (const double norm = j.row(e).norm(); norm > least)
            lengths[e] = norm;
        else if (group->eqOwner(rows[e]) == constraint &&
                 std::abs(r[rows[e]]) > 1e-6 * maxAbs(r))
            return std::vector<Id>{}; // it cannot hold, whatever others
        j.row(e) /= lengths[e];
    }
    Eigen::BDCSVD<MatrixXd> svd(j, Eigen::ComputeFullU);
    const VectorXd &sv = svd.singularValues();
    const double cut = 1e-8 * std::max(1.0, sv.size() ? sv[0] : 0.0);
    int rank = 0;
    while (rank < sv.size() && sv[rank] > cut)
        ++rank;
    if (rank == m)
        return others; // none depends on another: they stop the solve
    // The dependencies between the equations, one a column, and what
    // the constraint asks that they do not allow.
    const MatrixXd ties = svd.matrixU().rightCols(m - rank);
    VectorXd wrong = VectorXd::Zero(m - rank);
    std::map<Id, std::vector<int>> owned;
    for (int e = 0; e < m; ++e) {
        const Id owner = group->eqOwner(rows[e]);
        owned[owner].push_back(e);
        if (owner == constraint)
            wrong += ties.row(e).transpose() * r[rows[e]] / lengths[e];
    }
    if (wrong.norm() <= 1e-6 * maxAbs(r))
        return others; // it depends on no other: they stop the solve
    return freeing(ties, wrong, owned, constraint);
}

} // namespace dp
