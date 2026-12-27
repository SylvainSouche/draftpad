/// @file WatchedDelegate.h
/// Cells edited as usual, telling when an editor applies what was typed.
#pragma once

#include <QStyledItemDelegate>

class QAbstractItemView;

// @impl 0f87-6b22-48d1-3d48
/// Applying an edit runs a command, whose change would rebuild the view
/// while the editor is still at work on the cell: a rebuild is then to be
/// put off until the editor has closed.
class WatchedDelegate : public QStyledItemDelegate {
public:
    /// Watches the cells of a view, which owns the delegate.
    explicit WatchedDelegate(QAbstractItemView *view);
    /// Whether an editor is applying what was typed.
    bool applying() const { return applying_; }

    void setModelData(QWidget *editor, QAbstractItemModel *model,
                      const QModelIndex &index) const override;

private:
    mutable bool applying_ = false;
};
