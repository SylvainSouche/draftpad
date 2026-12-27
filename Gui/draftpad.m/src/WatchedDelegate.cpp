// Cells edited as usual, telling when an editor applies.
#include "WatchedDelegate.h"

#include <QAbstractItemView>

#include <utility>

WatchedDelegate::WatchedDelegate(QAbstractItemView *view)
    : QStyledItemDelegate(view)
{
    view->setItemDelegate(this);
}

void WatchedDelegate::setModelData(QWidget *editor, QAbstractItemModel *model,
                                   const QModelIndex &index) const
{
    const bool before = std::exchange(applying_, true);
    QStyledItemDelegate::setModelData(editor, model, index);
    applying_ = before;
}
