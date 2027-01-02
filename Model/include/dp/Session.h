/// @file Session.h
/// A drawing being edited, the clients editing it under leases, and the
/// commands that act on it.
#pragma once

#include <dp/Document.h>
#include <dp/DrawingFile.h>
#include <dp/Export.h>
#include <dp/Journal.h>
#include <dp/Script.h>
#include <dp/Solver.h>
#include <dp/Symbol.h>

#include <nlohmann/json.hpp>

#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>

namespace dp {

class Command;
class Registry;

/// A client of a session: the GUI, a script, an agent, one per
/// connection.
using ClientId = std::uint64_t;

/// The client of the in-process API, when none is named.
constexpr ClientId kLocalClient = 1;

/// The class of a lease.
enum class LeaseClass {
    First,   ///< Works directly on the main branch, committing each change.
    Servant, ///< Works on its own branch until it commits.
};

/// What a lease covers.
enum class LeaseScope { Model, Gui, Both };

/// The exclusive right to change the drawing.
struct Lease {
    ClientId client = 0;
    LeaseClass kind = LeaseClass::First;
    LeaseScope scope = LeaseScope::Model;
    double expires = 0;  ///< On the session clock, in seconds.
    int extensions = 0;  ///< Extensions granted so far.
};

/// The quantization of input (shift held while creating): a setting of
/// the running application, not of the drawing.
struct Quantization {
    double stepMm = 0;  ///< The base unit in mm; 0 for 1 drawing unit.
    double angle = 45;  ///< The base angle, in degrees.
};

/// The lease settings.
struct LeaseConfig {
    double seconds = 300;  ///< The lease time.
    int maxExtensions = 3; ///< Extensions granted even with requesters.
};

/// A servant's private working copy of the drawing.
struct Branch {
    /// One change on the branch: an operation of its own, or the undo
    /// of an operation committed on the main branch (a negative one).
    struct Entry {
        Operation op;
        bool negative = false;
    };
    Document doc;               ///< The working copy.
    std::uint64_t base = 0;     ///< The main version it started from.
    std::vector<Entry> pending; ///< Uncommitted changes, in order.
    std::vector<Entry> undone;  ///< What redo brings back, last on top.
};

/// The model side of one running application: the main branch of a
/// drawing and its history, its file, the leases and branches of its
/// clients, and the commands of the registry to act on it. The GUI,
/// scripts and MCP clients all go through execute().
class DP_API Session {
public:
    /// A session with an empty drawing.
    explicit Session(const Registry &registry);
    ~Session();

    /// The registry of types and commands.
    const Registry &registry() const { return *registry_; }

    /// The drawing as the current client sees it: its branch if it has
    /// one, otherwise the main branch (the last commit).
    Document &document();
    /// The drawing as the current client sees it.
    const Document &document() const;
    /// The drawing as a client sees it, as its file has it.
    nlohmann::json drawingOf(ClientId client) const;
    /// The main branch.
    Document &mainDocument() { return doc_; }
    /// The history of the main branch.
    Journal &journal() { return journal_; }
    /// The number of changes made to the main branch so far.
    std::uint64_t version() const { return version_; }

    /// The open file, or null for a drawing never saved.
    DrawingFile *file() { return file_.get(); }
    /// Sets, or with null closes, the open file.
    void setFile(std::unique_ptr<DrawingFile> file);

    /// The clipboard of copy, cut and paste: it outlives the drawing, so
    /// that features can be pasted into another one.
    nlohmann::json &clipboard() { return clipboard_; }

    // @impl 0f87-6b1c-3f2d-be22
    /// The symbol libraries: the default one, and those added; they
    /// outlive the drawing.
    SymbolLibraries &symbolLibraries() { return libraries_; }
    const SymbolLibraries &symbolLibraries() const { return libraries_; }

    /// The SVG of a symbol: the drawing's own copy, else a library's.
    /// @throws dp::Error "unknown-symbol"
    const std::string &symbolSource(const std::string &key) const;

    /// Makes sure the drawing has its copy of a library's symbol.
    /// @throws dp::Error "unknown-symbol"
    void useSymbol(const std::string &key);

    // @impl 0f87-6b31-5922-4f01
    /// Leaves what a command of a script changed to the next solve, or to
    /// the end of the script.
    void solveLater() { later_ = true; }

    /// The report of the last solve.
    const SolveReport &lastSolve() const { return lastSolve_; }

    /// Solves the current client's drawing and keeps the report.
    /// @param held      features to keep as they are if possible, such as
    ///                  the one an edit just changed
    /// @param preferred features to give way first, in order
    /// @param heldParams single params to keep, as (feature, index)
    const SolveReport &solve(
        const std::set<Id> &held = {},
        const std::vector<Id> &preferred = {},
        const std::set<std::pair<Id, std::size_t>> &heldParams = {});

    /// Runs a command for a client. One that changes the drawing needs
    /// the lease, taken on the fly as a first-class lease when it is
    /// free. One that modifies the model runs in a transaction: the
    /// drawing is solved afterwards, the change is recorded (committed
    /// for a first-class lease, on the branch for a servant), and any
    /// failure leaves the drawing unchanged.
    /// @throws dp::Error "unknown-command", "no-lease", or what the
    ///         command throws
    nlohmann::json execute(const std::string &command,
                           const nlohmann::json &params,
                           ClientId client = kLocalClient);

    /// A new client identifier, for a new connection. A connected client
    /// receives notifications.
    ClientId connect();
    /// Forgets a client: its lease, its place in line and its branch.
    void disconnect(ClientId client);
    /// The client the running command is for.
    ClientId currentClient() const { return current_; }

    /// Takes the notifications waiting for a client, oldest first, as
    /// JSON-RPC notifications: "lease.granted" when the lease comes to a
    /// client that waited for it, "lease.expired" to a holder whose
    /// lease ran out, "drawing.changed" with the new version to every
    /// other client when the main branch changes.
    std::vector<nlohmann::json> takeNotifications(ClientId client);

    /// @name Scripts and macros
    /// @{
    /// Whether commands run from a script may only read: set while a
    /// script.query runs.
    void setReadOnly(bool readOnly) { readOnly_ = readOnly; }
    /// Starts recording the current client's changes as a Lua macro.
    void startMacro();
    /// Stops recording and returns the macro.
    /// @throws dp::Error "not-recording"
    std::string stopMacro();
    /// The macro being recorded, or null.
    const MacroRecorder *macro() const;
    /// @}

    /// Lets time pass: expires a lease that ran out. A server calls it
    /// between requests.
    void tick() { expire(); }

    /// @name Leases
    /// @{
    /// Sets the clock leases are timed with, in seconds.
    void setClock(std::function<double()> clock);
    /// The lease settings.
    LeaseConfig &leaseConfig() { return leaseConfig_; }
    /// The quantization settings.
    Quantization &quantization() { return quantization_; }
    /// The lease, if someone holds it.
    const std::optional<Lease> &lease();
    /// Asks for the lease for the current client: granted at once when
    /// it is free and nobody is waiting before, else queued.
    /// @return whether it was granted
    bool requestLease(LeaseClass kind, LeaseScope scope);
    /// Extends the current client's lease: granted up to the configured
    /// number of extensions, and beyond while nobody waits.
    /// @throws dp::Error "no-lease" or "extension-refused"
    void extendLease();
    /// Gives the lease up; a servant's uncommitted changes stay on its
    /// branch.
    void releaseLease();
    /// Commits the current client's branch to the main branch.
    /// @return the number of changes committed
    /// @throws dp::Error "no-lease" or "stale-branch"
    std::size_t commit();
    /// Drops the current client's uncommitted changes.
    void discard();
    /// The current client's branch, if it has one.
    const Branch *branch() const;
    /// Whether a branch can no longer be committed: the main branch
    /// changed since it started.
    bool stale(const Branch &b) const { return b.base != version_; }
    /// The clients waiting for the lease, first first.
    std::vector<ClientId> waiting() const;
    /// @}

    /// @name History, as the current client sees it
    /// @{
    bool canUndo() const;
    bool canRedo() const;
    /// Undoes the last change: on a branch, its own changes first, then
    /// committed ones, as negative operations.
    /// @return the label of what was undone
    std::string undo();
    /// Redoes the last undone change.
    std::string redo();
    /// Starts the main branch over (new, open, close): needs a
    /// first-class lease.
    /// @throws dp::Error "needs-first-class"
    void resetDrawing();
    /// @}

private:
    struct Waiting {
        ClientId client;
        LeaseClass kind;
        LeaseScope scope;
    };

    Branch *ownBranch();
    nlohmann::json nestedCommand(const Command &command,
                                 const nlohmann::json &params);
    nlohmann::json runReading(const Command &command,
                              const nlohmann::json &params);
    void expire();
    void grant(ClientId client, LeaseClass kind, LeaseScope scope);
    void grantNext();
    std::size_t negatives(const Branch &b) const;
    void changedMain();
    /// Tells the macros that an operation was undone, or redone.
    void tellMacros(std::uint64_t operation, bool undone);
    void notify(ClientId client, const std::string &method,
                nlohmann::json params);

    const Registry *registry_;
    Document doc_;
    Journal journal_;
    std::uint64_t version_ = 0;
    std::unique_ptr<DrawingFile> file_;
    SolveReport lastSolve_;
    bool solved_ = false;
    bool later_ = false; ///< The command run leaves its solve for later.
    nlohmann::json clipboard_;
    SymbolLibraries libraries_;

    ClientId current_ = kLocalClient;
    ClientId nextClient_ = kLocalClient + 1;
    std::function<double()> clock_;
    LeaseConfig leaseConfig_;
    Quantization quantization_;
    std::optional<Lease> lease_;
    std::deque<Waiting> queue_;
    std::map<ClientId, Branch> branches_;
    std::map<ClientId, std::vector<nlohmann::json>> outbox_;
    int depth_ = 0;       // commands running, one inside another
    bool readOnly_ = false;
    std::map<ClientId, MacroRecorder> macros_;
    std::uint64_t operations_ = 0; // the serial of the last one
};

/// The JSON form of a solve report.
DP_API nlohmann::json solveReportToJson(const SolveReport &report);

/// The names of lease classes and scopes, in the API.
DP_API std::string leaseClassName(LeaseClass kind);
DP_API std::string leaseScopeName(LeaseScope scope);
/// @throws dp::Error "bad-params"
DP_API LeaseClass leaseClassFromName(const std::string &name);
/// @throws dp::Error "bad-params"
DP_API LeaseScope leaseScopeFromName(const std::string &name);

} // namespace dp
