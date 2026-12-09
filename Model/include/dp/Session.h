/// @file Session.h
/// A document being edited, and the commands that act on it.
#pragma once

#include <dp/Document.h>
#include <dp/DrawingFile.h>
#include <dp/Export.h>
#include <dp/Journal.h>
#include <dp/Solver.h>

#include <nlohmann/json.hpp>

#include <memory>
#include <string>

namespace dp {

class Registry;

/// The model side of one running application: a document, its undo
/// journal, its file, and the commands of the registry to act on it.
/// The GUI, scripts and MCP clients all go through execute().
class DP_API Session {
public:
    /// A session with an empty document.
    explicit Session(const Registry &registry);
    ~Session();

    /// The registry of types and commands.
    const Registry &registry() const { return *registry_; }

    /// The document.
    Document &document() { return doc_; }

    /// The document.
    const Document &document() const { return doc_; }

    /// The undo journal.
    Journal &journal() { return journal_; }

    /// The open file, or null for a drawing never saved.
    DrawingFile *file() { return file_.get(); }

    /// Sets, or with null closes, the open file.
    void setFile(std::unique_ptr<DrawingFile> file);

    /// The clipboard of copy, cut and paste: it outlives the drawing, so
    /// that features can be pasted into another one.
    nlohmann::json &clipboard() { return clipboard_; }

    /// The report of the last solve.
    const SolveReport &lastSolve() const { return lastSolve_; }

    /// Solves the document and keeps the report.
    /// @param held      features to keep as they are if possible, such as
    ///                  the one an edit just changed
    /// @param preferred features to give way first, in order
    /// @param heldParams single params to keep, as (feature, index)
    const SolveReport &solve(
        const std::set<Id> &held = {},
        const std::vector<Id> &preferred = {},
        const std::set<std::pair<Id, std::size_t>> &heldParams = {});

    /// Runs a command. One that modifies the model runs in a
    /// transaction: the drawing is solved afterwards, the change is
    /// recorded for undo, and any failure leaves the drawing unchanged.
    /// @throws dp::Error "unknown-command", or what the command throws
    nlohmann::json execute(const std::string &command,
                           const nlohmann::json &params);

private:
    const Registry *registry_;
    Document doc_;
    Journal journal_;
    std::unique_ptr<DrawingFile> file_;
    SolveReport lastSolve_;
    bool solved_ = false;
    nlohmann::json clipboard_;
};

/// The JSON form of a solve report.
DP_API nlohmann::json solveReportToJson(const SolveReport &report);

} // namespace dp
