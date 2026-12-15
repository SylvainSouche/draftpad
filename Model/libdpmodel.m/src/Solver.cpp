#include <dp/Document.h>
#include <dp/Error.h>
#include <dp/Evaluator.h>
#include <dp/FeatureType.h>
#include <dp/Solver.h>

#include <Eigen/Dense>
#include <Eigen/SVD>

#include <cmath>
#include <functional>
#include <optional>
#include <set>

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

/// The equations of a document over its variables. Evaluating moves
/// the document's params, so the problem works on a document it may
/// change; analyze() restores every value it touched.
class Problem {
public:
    /// The problem over every active geometry, or only over the features
    /// of a free set when one is given.
    Problem(Document &doc, const std::set<Id> *free,
            const std::set<std::pair<Id, std::size_t>> *heldParams =
                nullptr)
        : doc_(doc)
    {
        Evaluator ev(doc);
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
        std::set<Id> fixed = fixedByConstruction(doc);
        for (const auto &[id, f] : doc.features()) {
            if (!used.count(id))
                continue;
            const FeatureType &t = doc.typeOf(f);
            Role role = t.role(f);
            // @impl 0f87-6b19-6a10-24bd
            // Guides are inputs only: the solver never moves them.
            if (role == Role::Geometry && !fixed.count(id) &&
                (!free || free->count(id))) {
                std::vector<double> w = t.displacementWeights(f, ev);
                for (std::size_t k = 0; k < f.params.size(); ++k) {
                    if (heldParams && heldParams->count({id, k}))
                        continue;
                    vars_.push_back({id, k});
                    weights_.push_back(std::max(w[k], 1e-9));
                }
            }
            // @impl 0f87-6b19-72c5-acc8
            // An anchor acts as the equivalent point-on-curve equation.
            int own = f.active ? t.equationCount(f, ev) : 0;
            int n = f.active ? own + anchorRows(f, ev) : 0;
            if (n > 0) {
                int implied = own > 0 ? t.impliedEquations(f, ev) : 0;
                for (int e = 0; e < n; ++e)
                    implied_.push_back(e >= own - implied && e < own);
                eqs_.push_back({id, n});
                m_ += n;
            }
        }
    }

    int n() const { return static_cast<int>(vars_.size()); }
    int m() const { return m_; }

    /// The feature owning variable i.
    Id varOwner(int i) const { return vars_[i].first; }

    /// How much moving each variable by one unit displaces the drawing.
    VectorXd weights() const
    {
        return Eigen::Map<const VectorXd>(weights_.data(), n());
    }

    /// Whether equation row e may follow from the others.
    bool implied(int e) const { return implied_[e]; }

    /// The constraint owning equation row e.
    Id eqOwner(int e) const
    {
        for (const auto &[id, count] : eqs_) {
            if (e < count)
                return id;
            e -= count;
        }
        return 0;
    }

    VectorXd x() const
    {
        VectorXd v(n());
        for (int i = 0; i < n(); ++i)
            v[i] = doc_.get(vars_[i].first).params[vars_[i].second];
        return v;
    }

    void set(const VectorXd &v)
    {
        for (int i = 0; i < n(); ++i)
            setVar(i, v[i]);
    }

    void setVar(int i, double value)
    {
        auto [id, k] = vars_[i];
        std::vector<double> p = doc_.get(id).params;
        p[k] = value;
        doc_.setParams(id, p);
    }

    VectorXd residuals() const
    {
        VectorXd r(m_);
        Evaluator ev(doc_);
        int row = 0;
        for (const auto &[id, count] : eqs_) {
            const Feature &f = doc_.get(id);
            int own = count - anchorRows(f, ev);
            if (own > 0)
                doc_.typeOf(f).residuals(f, ev, r.data() + row);
            int k = row + own;
            for (const Ref &a : f.anchors) {
                Vec2 p = ev.point(Ref{id, {}});
                if (ev.shape(a) == Shape::Point) {
                    Vec2 d = p - ev.point(a);
                    r[k++] = d.x;
                    r[k++] = d.y;
                } else {
                    r[k++] = offCurve(p, a, ev);
                }
            }
            row += count;
        }
        return r;
    }

    /// The Jacobian, by central differences.
    MatrixXd jacobian()
    {
        MatrixXd j(m_, n());
        VectorXd x0 = x();
        for (int i = 0; i < n(); ++i) {
            double h = 1e-7 * std::max(1.0, std::abs(x0[i]));
            setVar(i, x0[i] + h);
            VectorXd plus = residuals();
            setVar(i, x0[i] - h);
            VectorXd minus = residuals();
            setVar(i, x0[i]);
            j.col(i) = (plus - minus) / (2 * h);
        }
        return j;
    }

private:
    Document &doc_;
    std::vector<std::pair<Id, std::size_t>> vars_;
    std::vector<double> weights_;
    std::vector<std::pair<Id, int>> eqs_;
    std::vector<bool> implied_;
    int m_ = 0;
};

// @impl 0f87-6b21-165f-64bc
/// The equation rows to analyse: all but the implied ones that follow
/// from the rest, which are no over-constraint.
std::vector<int> independentRows(const Problem &p, const MatrixXd &j)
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

double maxAbs(const VectorXd &v)
{
    return v.size() ? v.lpNorm<Eigen::Infinity>() : 0.0;
}

// @impl 0f87-6b19-659a-32d5
void analyse(Problem &p, const Document &doc, const SolveOptions &opt,
             SolveReport &report)
{
    report.variables = p.n();
    report.equations = p.m();
    std::vector<bool> determined(p.n(), false);
    std::set<Id> over;
    if (p.n() > 0 && p.m() > 0) {
        MatrixXd all = p.jacobian();
        const std::vector<int> rows = independentRows(p, all);
        const int m = static_cast<int>(rows.size());
        MatrixXd j(m, p.n());
        for (int e = 0; e < m; ++e)
            j.row(e) = all.row(rows[e]);
        Eigen::BDCSVD<MatrixXd> svd(j, Eigen::ComputeFullU |
                                           Eigen::ComputeFullV);
        const VectorXd &sv = svd.singularValues();
        double cut = 1e-8 * std::max(1.0, sv.size() ? sv[0] : 0.0);
        int rank = 0;
        while (rank < sv.size() && sv[rank] > cut)
            ++rank;
        report.dof = p.n() - rank;
        MatrixXd null = svd.matrixV().rightCols(p.n() - rank);
        for (int i = 0; i < p.n(); ++i)
            determined[i] = null.row(i).norm() < 1e-6;
        MatrixXd leftNull = svd.matrixU().rightCols(m - rank);
        for (int e = 0; e < m; ++e)
            if (leftNull.row(e).norm() > 1e-6)
                over.insert(p.eqOwner(rows[e]));
    } else {
        report.dof = p.n();
    }
    if (!report.converged) {
        VectorXd r = p.residuals();
        for (int e = 0; e < p.m(); ++e)
            if (std::abs(r[e]) > opt.tolerance)
                over.insert(p.eqOwner(e));
    }
    report.overConstraints.assign(over.begin(), over.end());

    std::map<Id, bool> ownFull;
    for (int i = 0; i < p.n(); ++i) {
        auto [it, fresh] = ownFull.emplace(p.varOwner(i), true);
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

} // namespace

namespace {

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

} // namespace

// @impl 0f87-6b19-659a-32d5
SolveReport Solver::solve(Document &doc, const SolveOptions &opt)
{
    Document before = doc;
    for (bool hold : {true, false}) {
        if (!hold && opt.held.empty() && opt.heldParams.empty())
            break;
        // The fewest features that can give way, newest first: older
        // geometry stays where it is while the constraints allow it.
        std::vector<Id> order = moveOrder(doc, opt, hold);
        std::size_t k = std::min<std::size_t>(1, order.size());
        for (;;) {
            std::set<Id> free(order.begin(), order.begin() + k);
            int iterations = 0;
            if (solveOnce(doc, opt, free, hold, iterations)) {
                SolveReport report = analyze(doc, opt);
                report.iterations = iterations;
                return report;
            }
            doc = before;
            if (k == order.size())
                break;
            k = std::min(order.size(), 2 * k);
        }
    }
    // Unsatisfiable: analysed at the least-squares point of the whole
    // drawing, so that the conflict shows, then given back unchanged.
    // @impl 0f87-6b19-6d53-fe35
    Problem p(doc, nullptr);
    SolveReport report;
    int iterations = 0;
    solveOnce(doc, opt, std::nullopt, false, iterations);
    report.iterations = iterations;
    report.residual = maxAbs(p.residuals());
    report.converged = false;
    analyse(p, doc, opt, report);
    doc = before;
    return report;
}

bool Solver::solveOnce(Document &doc, const SolveOptions &opt,
                       const std::optional<std::set<Id>> &free, bool hold,
                       int &iterations)
{
    Problem p(doc, free ? &*free : nullptr,
              hold ? &opt.heldParams : nullptr);
    VectorXd r = p.residuals();
    // @impl 0f87-6b19-6d53-fe35
    // Steps of least weighted displacement: with W the displacement
    // weights, the minimum-norm solution of (J W^-1) y = -r, x = W^-1 y.
    VectorXd w = p.weights();
    while (maxAbs(r) > opt.tolerance && iterations < opt.maxIterations &&
           p.n() > 0) {
        ++iterations;
        MatrixXd j = p.jacobian() * w.cwiseInverse().asDiagonal();
        Eigen::CompleteOrthogonalDecomposition<MatrixXd> cod(j);
        VectorXd dx = (cod.solve(-r)).cwiseQuotient(w);
        VectorXd x = p.x();
        double before = r.squaredNorm();
        bool improved = false;
        for (double step = 1; step > 1e-4; step /= 2) {
            p.set(x + step * dx);
            VectorXd trial = p.residuals();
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

SolveReport Solver::analyze(const Document &doc, const SolveOptions &opt)
{
    // Analysis perturbs values to differentiate, and puts them back.
    Document &mutableDoc = const_cast<Document &>(doc);
    Problem p(mutableDoc, nullptr);
    SolveReport report;
    report.residual = maxAbs(p.residuals());
    report.converged = report.residual <= opt.tolerance;
    analyse(p, doc, opt, report);
    return report;
}

// @impl 0f87-6b21-2140-d6f3
std::optional<std::vector<Id>>
Solver::blocking(const Document &doc, Id constraint, const SolveOptions &opt)
{
    Problem p(const_cast<Document &>(doc), nullptr); // puts back, as above
    const VectorXd r = p.residuals();
    std::set<Id> unsatisfied;
    for (int e = 0; e < p.m(); ++e)
        if (std::abs(r[e]) > opt.tolerance)
            unsatisfied.insert(p.eqOwner(e));
    if (!unsatisfied.count(constraint))
        return std::nullopt;
    unsatisfied.erase(constraint);
    const std::vector<Id> others(unsatisfied.begin(), unsatisfied.end());
    if (p.n() == 0)
        return others;

    const MatrixXd all = p.jacobian();
    const std::vector<int> rows = independentRows(p, all);
    const int m = static_cast<int>(rows.size());
    MatrixXd j(m, p.n());
    for (int e = 0; e < m; ++e)
        j.row(e) = all.row(rows[e]);
    Eigen::BDCSVD<MatrixXd> svd(j, Eigen::ComputeFullU);
    const VectorXd &sv = svd.singularValues();
    const double cut = 1e-8 * std::max(1.0, sv.size() ? sv[0] : 0.0);
    int rank = 0;
    while (rank < sv.size() && sv[rank] > cut)
        ++rank;
    // The dependencies between the equations, one a column, and what
    // the constraint asks that they do not allow.
    const MatrixXd ties = svd.matrixU().rightCols(m - rank);
    VectorXd wrong = VectorXd::Zero(m - rank);
    std::map<Id, std::vector<int>> owned;
    for (int e = 0; e < m; ++e) {
        const Id owner = p.eqOwner(rows[e]);
        owned[owner].push_back(e);
        if (owner == constraint)
            wrong += ties.row(e).transpose() * r[rows[e]];
    }
    const double size = wrong.norm();
    if (size <= 1e-6 * maxAbs(r))
        return others; // it depends on no other: they stop the solve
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

} // namespace dp
