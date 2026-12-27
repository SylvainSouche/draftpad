// Undo and redo: what a command changed, back and forth.
#include <dp/Document.h>
#include <dp/Error.h>
#include <dp/Journal.h>

namespace dp {

Snapshot Snapshot::of(const Document &doc)
{
    return {doc.unit(), doc.features(), doc.tabs(), doc.focus()};
}

Operation Operation::between(std::string label, const Snapshot &before,
                             const Snapshot &after)
{
    Operation op{std::move(label), before.unit, after.unit, {},
                 before.tabs,      after.tabs, before.focus,
                 after.focus,      0};
    auto b = before.features.begin();
    auto a = after.features.begin();
    while (b != before.features.end() || a != after.features.end()) {
        if (a == after.features.end() ||
            (b != before.features.end() && b->first < a->first)) {
            op.changes.push_back({b->first, b->second, std::nullopt});
            ++b;
        } else if (b == before.features.end() || a->first < b->first) {
            op.changes.push_back({a->first, std::nullopt, a->second});
            ++a;
        } else {
            if (!(b->second == a->second))
                op.changes.push_back({a->first, b->second, a->second});
            ++a;
            ++b;
        }
    }
    return op;
}

bool Operation::empty() const
{
    return changes.empty() && unitBefore == unitAfter &&
           tabsBefore == tabsAfter;
}

void Operation::apply(Document &doc, bool forwards) const
{
    doc.setUnit(forwards ? unitAfter : unitBefore);
    // The tabs first: the features restored are on their layers.
    doc.setTabs(forwards ? tabsAfter : tabsBefore);
    // @impl 0f87-6b19-f781-c154
    // And which tab was active, which layers current.
    doc.setFocus(forwards ? focusAfter : focusBefore);
    for (const Change &c : changes)
        doc.restore(c.id, forwards ? c.after : c.before);
}

void Journal::record(Operation op)
{
    ops_.resize(done_);
    ops_.push_back(std::move(op));
    done_ = ops_.size();
}

// @impl 0f87-6b19-659a-8415
std::string Journal::undo(Document &doc)
{
    if (!canUndo())
        throw Error("nothing-to-undo", "there is nothing to undo");
    const Operation &op = ops_[--done_];
    op.apply(doc, false);
    return op.label;
}

std::string Journal::redo(Document &doc)
{
    if (!canRedo())
        throw Error("nothing-to-redo", "there is nothing to redo");
    const Operation &op = ops_[done_++];
    op.apply(doc, true);
    return op.label;
}

void Journal::clear()
{
    ops_.clear();
    done_ = 0;
}

} // namespace dp
