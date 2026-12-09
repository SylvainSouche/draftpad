#include <dp/Error.h>
#include <dp/Registry.h>
#include <dp/Session.h>

namespace dp {

Session::Session(const Registry &registry)
    : registry_(&registry), doc_(registry)
{
}

Session::~Session() = default;

void Session::setFile(std::unique_ptr<DrawingFile> file)
{
    file_ = std::move(file);
}

const SolveReport &
Session::solve(const std::set<Id> &held, const std::vector<Id> &preferred,
               const std::set<std::pair<Id, std::size_t>> &heldParams)
{
    SolveOptions opt;
    opt.held = held;
    opt.preferred = preferred;
    opt.heldParams = heldParams;
    lastSolve_ = Solver::solve(doc_, opt);
    solved_ = true;
    return lastSolve_;
}

// @impl 0f87-6b19-659a-1f4f
nlohmann::json Session::execute(const std::string &name,
                                const nlohmann::json &params)
{
    const Command *command = registry_->command(name);
    if (!command)
        throw Error("unknown-command", "unknown command '" + name + "'");
    nlohmann::json p = params.is_null() ? nlohmann::json::object()
                                        : params;
    if (!p.is_object())
        throw Error("bad-params", "parameters must be an object");
    if (!command->modifiesModel())
        return command->run(*this, p);

    Snapshot before = Snapshot::of(doc_);
    nlohmann::json result;
    try {
        solved_ = false;
        result = command->run(*this, p);
        if (!solved_) // a command may solve itself, to report the result
            solve();
    } catch (...) {
        Operation::between({}, before, Snapshot::of(doc_))
            .apply(doc_, false);
        throw;
    }
    Operation op = Operation::between(name, before, Snapshot::of(doc_));
    if (!op.empty())
        journal_.record(std::move(op));
    return result;
}

nlohmann::json solveReportToJson(const SolveReport &r)
{
    nlohmann::json states = nlohmann::json::object();
    for (const auto &[id, s] : r.states)
        states[idToString(id)] = dofStateName(s);
    nlohmann::json over = nlohmann::json::array();
    for (Id id : r.overConstraints)
        over.push_back(idToString(id));
    return {{"converged", r.converged},
            {"iterations", r.iterations},
            {"residual", r.residual},
            {"variables", r.variables},
            {"equations", r.equations},
            {"dof", r.dof},
            {"states", states},
            {"overConstraints", over}};
}

} // namespace dp
