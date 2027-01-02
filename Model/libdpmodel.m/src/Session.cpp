// A drawing being edited: its clients, their leases, and commands run
// one at a time, each a step of undo.
#include <dp/Command.h>
#include <dp/Error.h>
#include <dp/Registry.h>
#include <dp/Schema.h>
#include <dp/Script.h>
#include <dp/Serializer.h>
#include <dp/Session.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <utility>

namespace dp {

Session::Session(const Registry &registry)
    : registry_(&registry), doc_(registry), clock_([] {
          using namespace std::chrono;
          return duration<double>(steady_clock::now().time_since_epoch())
              .count();
      })
{
}

Session::~Session() = default;

void Session::setFile(std::unique_ptr<DrawingFile> file)
{
    file_ = std::move(file);
}

Branch *Session::ownBranch()
{
    auto it = branches_.find(current_);
    return it == branches_.end() ? nullptr : &it->second;
}

const Branch *Session::branch() const
{
    auto it = branches_.find(current_);
    return it == branches_.end() ? nullptr : &it->second;
}

Document &Session::document()
{
    Branch *b = ownBranch();
    return b ? b->doc : doc_;
}

// @impl 0f87-6b1c-3f2d-be22
const std::string &Session::symbolSource(const std::string &key) const
{
    const auto &own = document().symbols();
    if (auto it = own.find(key); it != own.end())
        return it->second;
    if (const SymbolEntry *e = libraries_.find(key))
        return e->svg;
    throw Error("unknown-symbol", "no symbol " + key);
}

void Session::useSymbol(const std::string &key)
{
    document().defineSymbol(key, symbolSource(key));
}

const Document &Session::document() const
{
    const Branch *b = branch();
    return b ? b->doc : doc_;
}

nlohmann::json Session::drawingOf(ClientId client) const
{
    auto it = branches_.find(client);
    return documentToJson(it == branches_.end() ? doc_ : it->second.doc);
}

const SolveReport &
Session::solve(const std::set<Id> &held, const std::vector<Id> &preferred,
               const std::set<std::pair<Id, std::size_t>> &heldParams)
{
    SolveOptions opt;
    opt.held = held;
    opt.preferred = preferred;
    opt.heldParams = heldParams;
    lastSolve_ = Solver::solve(document(), opt);
    solved_ = true;
    return lastSolve_;
}

ClientId Session::connect()
{
    ClientId c = nextClient_++;
    outbox_[c];
    return c;
}

// @impl 0f87-6b19-975f-282f
void Session::notify(ClientId client, const std::string &method,
                     nlohmann::json params)
{
    auto it = outbox_.find(client);
    if (it == outbox_.end())
        return; // not connected: nobody to tell
    it->second.push_back({{"jsonrpc", "2.0"},
                          {"method", method},
                          {"params", std::move(params)}});
}

std::vector<nlohmann::json> Session::takeNotifications(ClientId client)
{
    auto it = outbox_.find(client);
    if (it == outbox_.end())
        return {};
    return std::exchange(it->second, {});
}

void Session::disconnect(ClientId client)
{
    expire();
    macros_.erase(client);
    std::erase_if(queue_,
                  [&](const Waiting &w) { return w.client == client; });
    branches_.erase(client);
    outbox_.erase(client);
    if (lease_ && lease_->client == client) {
        lease_.reset();
        grantNext();
    }
}

// @impl 0f87-6b19-952a-7acb
void Session::setClock(std::function<double()> clock)
{
    clock_ = std::move(clock);
}

const std::optional<Lease> &Session::lease()
{
    expire();
    return lease_;
}

void Session::expire()
{
    // An expired lease is gone; a servant's changes stay on its branch.
    if (lease_ && clock_() >= lease_->expires) {
        ClientId holder = lease_->client;
        lease_.reset();
        notify(holder, "lease.expired", nlohmann::json::object());
        grantNext();
    }
}

void Session::grant(ClientId client, LeaseClass kind, LeaseScope scope)
{
    lease_ = Lease{client, kind, scope, clock_() + leaseConfig_.seconds, 0};
    if (kind == LeaseClass::Servant && !branches_.count(client))
        branches_.emplace(client, Branch{doc_, version_, {}, {}});
    if (kind == LeaseClass::First)
        branches_.erase(client); // a first-class client works on main
}

void Session::grantNext()
{
    if (lease_ || queue_.empty())
        return;
    Waiting w = queue_.front();
    queue_.pop_front();
    grant(w.client, w.kind, w.scope);
    notify(w.client, "lease.granted",
           {{"class", leaseClassName(w.kind)},
            {"scope", leaseScopeName(w.scope)},
            {"seconds", leaseConfig_.seconds}});
}

bool Session::requestLease(LeaseClass kind, LeaseScope scope)
{
    expire();
    if (lease_ && lease_->client == current_) {
        if (lease_->kind != kind)
            throw Error("lease-held", "release the lease to change its "
                                      "class");
        lease_->scope = scope;
        return true;
    }
    if (kind == LeaseClass::First) {
        const Branch *b = branch();
        if (b && !b->pending.empty())
            throw Error("uncommitted", "commit or discard the branch "
                                       "before working on main");
    }
    bool first = queue_.empty() || queue_.front().client == current_;
    if (!lease_ && first) {
        std::erase_if(queue_, [&](const Waiting &w) {
            return w.client == current_;
        });
        grant(current_, kind, scope);
        return true;
    }
    auto it = std::find_if(queue_.begin(), queue_.end(),
                           [&](const Waiting &w) {
                               return w.client == current_;
                           });
    if (it == queue_.end())
        queue_.push_back({current_, kind, scope});
    else
        *it = {current_, kind, scope};
    return false;
}

void Session::extendLease()
{
    expire();
    if (!lease_ || lease_->client != current_)
        throw Error("no-lease", "the lease is not held");
    if (lease_->extensions >= leaseConfig_.maxExtensions &&
        !queue_.empty())
        throw Error("extension-refused",
                    "others are waiting for the lease");
    ++lease_->extensions;
    lease_->expires = clock_() + leaseConfig_.seconds;
}

void Session::releaseLease()
{
    expire();
    if (!lease_ || lease_->client != current_)
        return;
    lease_.reset();
    grantNext();
}

std::size_t Session::commit()
{
    expire();
    Branch *b = ownBranch();
    if (!lease_ || lease_->client != current_)
        throw Error("no-lease", "committing needs the lease");
    if (!b)
        return 0; // first class: everything is committed already
    if (stale(*b))
        throw Error("stale-branch", "the drawing changed since the "
                                    "branch started: it cannot be "
                                    "committed");
    std::size_t n = b->pending.size();
    // @impl 0f87-6b38-c1c7-bc7f
    // What the styles on the branch use: no operation has them.
    for (const auto &[key, svg] : b->doc.symbols())
        doc_.defineSymbol(key, svg);
    for (const Branch::Entry &e : b->pending) {
        if (e.negative) {
            journal_.undo(doc_);
        } else {
            e.op.apply(doc_, true);
            journal_.record(e.op);
        }
    }
    if (n > 0)
        changedMain();
    *b = Branch{doc_, version_, {}, {}};
    return n;
}

void Session::discard()
{
    expire();
    Branch *b = ownBranch();
    if (!b)
        return;
    if (lease_ && lease_->client == current_)
        *b = Branch{doc_, version_, {}, {}};
    else
        branches_.erase(current_);
}

std::vector<ClientId> Session::waiting() const
{
    std::vector<ClientId> v;
    for (const Waiting &w : queue_)
        v.push_back(w.client);
    return v;
}

void Session::changedMain()
{
    ++version_;
    for (auto &[client, box] : outbox_)
        if (client != current_)
            notify(client, "drawing.changed", {{"version", version_}});
}

std::size_t Session::negatives(const Branch &b) const
{
    return static_cast<std::size_t>(
        std::count_if(b.pending.begin(), b.pending.end(),
                      [](const Branch::Entry &e) { return e.negative; }));
}

bool Session::canUndo() const
{
    const Branch *b = branch();
    if (!b)
        return journal_.canUndo();
    if (!b->pending.empty() && !b->pending.back().negative)
        return true;
    return !stale(*b) && journal_.done() > negatives(*b);
}

bool Session::canRedo() const
{
    const Branch *b = branch();
    return b ? !b->undone.empty() : journal_.canRedo();
}

std::string Session::undo()
{
    Branch *b = ownBranch();
    if (!b) {
        std::string label = journal_.undo(doc_);
        changedMain();
        tellMacros(journal_.at(journal_.done()).serial, true);
        return label;
    }
    if (!b->pending.empty() && !b->pending.back().negative) {
        Branch::Entry e = std::move(b->pending.back());
        b->pending.pop_back();
        e.op.apply(b->doc, false);
        b->undone.push_back(e);
        tellMacros(e.op.serial, true);
        return e.op.label;
    }
    // Beyond the branch: a committed operation, undone by a negative
    // operation that reaches the main branch with the next commit.
    if (stale(*b))
        throw Error("stale-branch", "the drawing changed since the branch "
                                    "started");
    std::size_t k = negatives(*b);
    if (journal_.done() <= k)
        throw Error("nothing-to-undo", "there is nothing to undo");
    const Operation &op = journal_.at(journal_.done() - 1 - k);
    op.apply(b->doc, false);
    b->pending.push_back({op, true});
    b->undone.push_back({op, true});
    tellMacros(op.serial, true);
    return op.label;
}

// @impl 0f87-6b29-60dd-22e2
void Session::tellMacros(std::uint64_t operation, bool undone)
{
    // An undo on a branch is seen by its own client only.
    const bool own = ownBranch() != nullptr;
    for (auto &[client, macro] : macros_) {
        if (own && client != current_)
            continue;
        if (undone)
            macro.undone(operation);
        else
            macro.redone(operation);
    }
}

std::string Session::redo()
{
    Branch *b = ownBranch();
    if (!b) {
        std::string label = journal_.redo(doc_);
        changedMain();
        tellMacros(journal_.at(journal_.done() - 1).serial, false);
        return label;
    }
    if (b->undone.empty())
        throw Error("nothing-to-redo", "there is nothing to redo");
    Branch::Entry e = std::move(b->undone.back());
    b->undone.pop_back();
    e.op.apply(b->doc, true);
    std::string label = e.op.label;
    tellMacros(e.op.serial, false);
    if (e.negative)
        b->pending.pop_back(); // the negative operation on top
    else
        b->pending.push_back(std::move(e));
    return label;
}

void Session::resetDrawing()
{
    if (ownBranch())
        throw Error("needs-first-class", "only a first-class lease "
                                         "replaces the drawing");
    journal_.clear();
    changedMain();
}

namespace {

/// The features a document has that a snapshot of it did not.
std::vector<Id> createdBetween(const Snapshot &before, const Document &doc)
{
    std::vector<Id> v;
    for (const auto &[id, f] : doc.features())
        if (!before.features.count(id))
            v.push_back(id);
    return v;
}

} // namespace

// @impl 0f87-6b19-993d-5d2a
// A command a script runs: part of the script's one transaction, so it
// is not recorded on its own, and the history and leases stay out of
// reach.
nlohmann::json Session::nestedCommand(const Command &command,
                                      const nlohmann::json &p)
{
    const std::string name = command.name();
    for (const char *outside : {"lease.", "script.", "macro."})
        if (name.rfind(outside, 0) == 0)
            throw Error("not-in-script", name + " does not run inside a "
                                                "script");
    if (readOnly_ && command.access() != Access::Reads)
        throw Error("read-only-script", "this script may only read");
    if (!command.changesDrawing())
        return runReading(command, p);
    if (!command.modifiesModel())
        throw Error("not-in-script", name + " does not run inside a "
                                            "script");
    Document &doc = document();
    Snapshot before = Snapshot::of(doc);
    bool solvedBefore = solved_;
    const SolveReport reportBefore = lastSolve_;
    try {
        solved_ = later_ = false;
        nlohmann::json result = command.run(*this, p);
        if (!solved_ && !later_)
            solve();
        // @impl 0f87-6b31-5922-4f01
        // Left for later, the script is to solve even if it did before.
        solved_ = !later_ && (solvedBefore || solved_);
        auto macro = macros_.find(current_);
        if (macro != macros_.end())
            macro->second.record(name, p, result, doc,
                                 createdBetween(before, doc));
        return result;
    } catch (...) {
        Operation::between({}, before, Snapshot::of(doc)).apply(doc, false);
        solved_ = solvedBefore;
        lastSolve_ = reportBefore;
        throw;
    }
}

void Session::startMacro() { macros_[current_] = MacroRecorder(); }

const MacroRecorder *Session::macro() const
{
    auto it = macros_.find(current_);
    return it == macros_.end() ? nullptr : &it->second;
}

// @impl 0f87-6b29-60dd-22e2
// A command that changes nothing in the drawing. A macro keeps those
// that its next lines depend on: what is copied, to be pasted, and the
// tab and layer that new features go on.
nlohmann::json Session::runReading(const Command &command,
                                   const nlohmann::json &p)
{
    nlohmann::json result = command.run(*this, p);
    auto macro = macros_.find(current_);
    const std::string name = command.name();
    if (macro != macros_.end() &&
        (name == "edit.copy" || name == "tab.activate" ||
         name == "layer.setCurrent"))
        macro->second.record(name, p, result, document(), {});
    return result;
}

std::string Session::stopMacro()
{
    auto it = macros_.find(current_);
    if (it == macros_.end())
        throw Error("not-recording", "no macro is being recorded");
    std::string script = it->second.script();
    macros_.erase(it);
    return script;
}

namespace {

/// Whether a text is UTF-8: no byte astray, no form longer than it takes,
/// no surrogate, nothing past U+10FFFF.
bool isUtf8(const std::string &s)
{
    for (std::size_t i = 0; i < s.size();) {
        const auto byte = [&s](std::size_t k) {
            return k < s.size() ? static_cast<unsigned char>(s[k]) : 0u;
        };
        const unsigned lead = byte(i);
        const std::size_t more = lead < 0x80   ? 0
                                 : lead < 0xc2 ? 4
                                 : lead < 0xe0 ? 1
                                 : lead < 0xf0 ? 2
                                 : lead < 0xf5 ? 3
                                               : 4;
        if (more == 4)
            return false;
        for (std::size_t k = 1; k <= more; ++k)
            if ((byte(i + k) & 0xc0) != 0x80)
                return false;
        const unsigned next = byte(i + 1);
        if ((lead == 0xe0 && next < 0xa0) || (lead == 0xed && next > 0x9f) ||
            (lead == 0xf0 && next < 0x90) || (lead == 0xf4 && next > 0x8f))
            return false;
        i += more + 1;
    }
    return true;
}

// @impl 0f87-6b38-c1c7-7763
/// Checks that a file can hold what a command is given: JSON has no
/// infinite number, and only UTF-8 text.
/// @throws dp::Error "bad-value"
void checkStorable(const nlohmann::json &given)
{
    std::vector<const nlohmann::json *> left{&given};
    while (!left.empty()) {
        const nlohmann::json &v = *left.back();
        left.pop_back();
        if (v.is_number_float() && !std::isfinite(v.get<double>()))
            throw Error("bad-value", "a number is finite");
        if (v.is_string() && !isUtf8(v.get_ref<const std::string &>()))
            throw Error("bad-value", "a text is UTF-8");
        if (!v.is_structured())
            continue;
        for (const auto &[key, inside] : v.items()) {
            if (v.is_object() && !isUtf8(key))
                throw Error("bad-value", "a name is UTF-8");
            left.push_back(&inside);
        }
    }
}

} // namespace

// @impl 0f87-6b19-659a-1f4f
nlohmann::json Session::execute(const std::string &name,
                                const nlohmann::json &params,
                                ClientId client)
{
    const Command *command = registry_->command(name);
    if (!command)
        throw Error("unknown-command", "unknown command '" + name + "'");
    nlohmann::json p = params.is_null() ? nlohmann::json::object()
                                        : params;
    if (!p.is_object())
        throw Error("bad-params", "parameters must be an object");
    schema::check(name, command->inputSchema(), p);
    if (name.rfind("script.", 0) != 0) // its text is no value kept
        checkStorable(p);
    struct Current {
        ClientId &slot, saved;
        int &depth;
        ~Current()
        {
            slot = saved;
            --depth;
        }
    } restore{current_, current_, depth_};
    bool nested = depth_++ > 0;
    current_ = client;
    if (nested)
        return nestedCommand(*command, p);
    expire();
    // @impl 0f87-6b38-eb2d-28b3
    // Whoever has the lease decides what is written, and the user at the
    // window, who is not to wait for an agent to save.
    if (command->access() == Access::Files && client != kLocalClient &&
        lease_ && lease_->client != client)
        throw Error("no-lease", "another client holds the lease",
                    {{"holder", lease_->client}});
    if (!command->changesDrawing())
        return runReading(*command, p);

    // @impl 0f87-6b19-952a-7acb
    // Changing the drawing needs the lease; a free one is taken on the
    // fly, first class.
    if (!lease_ || lease_->client != client) {
        if (lease_ || !requestLease(LeaseClass::First, LeaseScope::Model))
            throw Error("no-lease", "another client holds the lease",
                        {{"holder", lease_ ? lease_->client : 0}});
    }
    if (lease_->scope == LeaseScope::Gui)
        throw Error("no-lease", "the lease does not cover the model");
    // Undo and redo change what a macro has; the other commands on the
    // history, new, open and close, do not run in a script.
    if (!command->modifiesModel())
        return command->run(*this, p);

    Document &doc = document();
    Snapshot before = Snapshot::of(doc);
    const SolveReport reportBefore = lastSolve_;
    nlohmann::json result;
    auto recording = macros_.find(client);
    std::optional<MacroRecorder> recorded;
    if (recording != macros_.end())
        recorded = recording->second;
    try {
        solved_ = false;
        result = command->run(*this, p);
        if (!solved_) // a command may solve itself, to report the result
            solve();
    } catch (...) {
        Operation::between({}, before, Snapshot::of(doc)).apply(doc, false);
        lastSolve_ = reportBefore; // of the drawing given back
        if (recorded) // forget what a failed script did
            recording->second = *recorded;
        throw;
    }
    // @impl 0f87-6b19-993d-5d2a
    // A macro records what a script did, not the script.
    auto macro = macros_.find(client);
    if (macro != macros_.end() && name.rfind("script.", 0) != 0)
        macro->second.record(name, p, result, doc,
                             createdBetween(before, doc));
    Operation op = Operation::between(name, before, Snapshot::of(doc));
    op.serial = ++operations_;
    // @impl 0f87-6b29-60dd-22e2
    if (op.empty()) {
        if (recorded && macro != macros_.end()) // not a change
            macro->second = std::move(*recorded);
        return result;
    }
    if (recorded && macro != macros_.end())
        macro->second.seal(recorded->size(), op.serial);
    if (Branch *b = ownBranch()) {
        b->pending.push_back({std::move(op), false});
        b->undone.clear();
    } else {
        journal_.record(std::move(op));
        changedMain();
    }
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

std::string leaseClassName(LeaseClass kind)
{
    return kind == LeaseClass::First ? "first" : "servant";
}

std::string leaseScopeName(LeaseScope scope)
{
    switch (scope) {
    case LeaseScope::Model:
        return "model";
    case LeaseScope::Gui:
        return "gui";
    default:
        return "both";
    }
}

LeaseClass leaseClassFromName(const std::string &name)
{
    if (name == "first")
        return LeaseClass::First;
    if (name == "servant")
        return LeaseClass::Servant;
    throw Error("bad-params", "a lease class is first or servant");
}

LeaseScope leaseScopeFromName(const std::string &name)
{
    if (name == "model")
        return LeaseScope::Model;
    if (name == "gui")
        return LeaseScope::Gui;
    if (name == "both")
        return LeaseScope::Both;
    throw Error("bad-params", "a lease scope is model, gui or both");
}

} // namespace dp
