/// @file Journal.h
/// Undo and redo, as recorded operations.
#pragma once

#include <dp/Document.h>
#include <dp/Export.h>
#include <dp/Feature.h>
#include <dp/Id.h>

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace dp {

class Document;

/// The state of a document, feature by feature, for computing changes.
struct DP_API Snapshot {
    std::string unit;                ///< The drawing unit.
    std::map<Id, Feature> features;  ///< Every feature.
    Tabs tabs;                       ///< The tabs and their layers.
    Document::Focus focus;           ///< The active tab, current layers.

    /// The current state of a document.
    static Snapshot of(const Document &doc);
};

/// One feature changed by an operation: absent before when created,
/// absent after when removed.
struct DP_API Change {
    Id id = 0;                      ///< The feature.
    std::optional<Feature> before;  ///< Its state before.
    std::optional<Feature> after;   ///< Its state after.
};

/// What one command did to a document.
struct DP_API Operation {
    std::string label;              ///< The command, for display.
    std::string unitBefore;         ///< Unit before.
    std::string unitAfter;          ///< Unit after.
    std::vector<Change> changes;    ///< Features changed.
    Tabs tabsBefore;                ///< Tabs and layers before.
    Tabs tabsAfter;                 ///< Tabs and layers after.
    Document::Focus focusBefore;    ///< Active tab, current layers before.
    Document::Focus focusAfter;     ///< And after.
    std::uint64_t serial = 0;       ///< Its number in the session; 0: none.

    /// The changes from one state to another.
    static Operation between(std::string label, const Snapshot &before,
                             const Snapshot &after);

    /// True when nothing changed.
    bool empty() const;

    /// Applies the operation forwards (redo) or backwards (undo).
    void apply(Document &doc, bool forwards) const;
};

/// The undo history of a document: strictly in reverse order, with no
/// selective undo.
class DP_API Journal {
public:
    /// Records a new operation; the redo history is discarded.
    void record(Operation op);

    /// True when there is an operation to undo.
    bool canUndo() const { return done_ > 0; }

    /// True when there is an operation to redo.
    bool canRedo() const { return done_ < ops_.size(); }

    /// The number of operations done, the others being undone.
    std::size_t done() const { return done_; }

    /// An operation, done or undone, by its place in the history.
    const Operation &at(std::size_t i) const { return ops_.at(i); }

    /// Undoes the last operation.
    /// @return its label
    /// @throws dp::Error "nothing-to-undo"
    std::string undo(Document &doc);

    /// Redoes the last undone operation.
    /// @return its label
    /// @throws dp::Error "nothing-to-redo"
    std::string redo(Document &doc);

    /// Forgets every operation.
    void clear();

private:
    std::vector<Operation> ops_;
    std::size_t done_ = 0;
};

} // namespace dp
