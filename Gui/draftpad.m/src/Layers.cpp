// The drawing's tabs, below the viewer as in a spreadsheet, the Layers
// pane, and the tree's tab and layer folders.
#include "Icons.h"
#include "MainWindow.h"
#include "Palette.h"

#include <QDropEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QRegularExpression>
#include <QShortcut>
#include <QTabBar>
#include <QTabWidget>
#include <QToolButton>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QVBoxLayout>

using json = nlohmann::json;

namespace {

/// The Layers pane's list: dragging a layer reorders the tab's layers
/// in the core, which then says how the list is.
class LayerList : public QTreeWidget {
public:
    std::function<void(const std::string &, int)> moved;

protected:
    void dropEvent(QDropEvent *e) override
    {
        QTreeWidgetItem *dragged = currentItem();
        if (!dragged || e->source() != this) {
            e->ignore();
            return;
        }
        QTreeWidgetItem *at = itemAt(e->position().toPoint());
        int from = indexOfTopLevelItem(dragged);
        int to = at ? indexOfTopLevelItem(at) : topLevelItemCount() - 1;
        if (at && dropIndicatorPosition() == BelowItem)
            ++to;
        if (to > from)
            --to; // the dragged row leaves its place first
        e->setDropAction(Qt::IgnoreAction);
        e->accept();
        if (to != from && moved)
            moved(dragged->data(0, Qt::UserRole).toString().toStdString(),
                  to);
    }
};

/// The key of a folder of the tree, as collapsed_ keeps it.
QString folderKey(const char *kind, const std::string &id)
{
    return QString(kind) + ":" + QString::fromStdString(id);
}

} // namespace

// @impl 0f87-6b19-fa5e-d130
QString MainWindow::displayName(const QString &name)
{
    static const QRegularExpression tab("^Tab(\\d+)$");
    static const QRegularExpression layer("^Layer(\\d+)$");
    if (name == "Default")
        return tr("Default");
    if (auto m = tab.match(name); m.hasMatch())
        return tr("Tab%1").arg(m.captured(1));
    if (auto m = layer.match(name); m.hasMatch())
        return tr("Layer%1").arg(m.captured(1));
    return name;
}

// @impl 0f87-6b19-fa5e-d130
QWidget *MainWindow::buildSheets()
{
    sheets_ = new QTabBar;
    sheets_->setObjectName("sheets");
    sheets_->setShape(QTabBar::RoundedSouth);
    sheets_->setMovable(true);
    sheets_->setExpanding(false);
    sheets_->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    sheets_->setUsesScrollButtons(false);
    sheets_->setDrawBase(false);
    sheets_->setDocumentMode(true);
    sheets_->setContextMenuPolicy(Qt::CustomContextMenu);
    auto *add = new QToolButton;
    add->setObjectName("addSheet");
    add->setIcon(dpIcon("add", IconStyle::Geometry));
    add->setAutoRaise(true);
    add->setToolTip(tr("New tab"));
    connect(add, &QToolButton::clicked, this, [this] {
        core_.run("tab.create");
    });
    connect(sheets_, &QTabBar::currentChanged, this, [this](int i) {
        if (syncing_ || i < 0)
            return;
        core_.run("tab.activate",
                  {{"tab", sheets_->tabData(i).toString().toStdString()}});
    });
    connect(sheets_, &QTabBar::tabMoved, this, [this](int, int to) {
        if (syncing_)
            return;
        core_.run("tab.move",
                  {{"tab", sheets_->tabData(to).toString().toStdString()},
                   {"index", to}});
    });
    // Renamed as in a spreadsheet: a double click on its name, or the
    // context menu.
    connect(sheets_, &QTabBar::tabBarDoubleClicked, this,
            &MainWindow::renameSheet);
    connect(sheets_, &QWidget::customContextMenuRequested, this,
            [this](QPoint at) {
                int i = sheets_->tabAt(at);
                if (i >= 0)
                    tabMenu(sheets_->tabData(i).toString().toStdString())
                        ->exec(sheets_->mapToGlobal(at));
            });
    auto *row = new QWidget;
    row->setObjectName("sheetRow");
    auto *h = new QHBoxLayout(row);
    h->setContentsMargins(4, 0, 4, 0);
    h->setSpacing(2);
    h->addWidget(sheets_);
    h->addWidget(add);
    h->addStretch(1);
    return row;
}

void MainWindow::renameSheet(int index)
{
    if (index < 0)
        return;
    std::string id = sheets_->tabData(index).toString().toStdString();
    auto *edit = new QLineEdit(sheets_->tabText(index), sheets_);
    edit->setObjectName("sheetName");
    edit->setGeometry(sheets_->tabRect(index));
    edit->selectAll();
    edit->show();
    edit->setFocus();
    auto done = std::make_shared<bool>(false);
    auto finish = [this, edit, id, done] {
        if (*done)
            return;
        *done = true;
        QString name = edit->text().trimmed();
        edit->deleteLater();
        if (!name.isEmpty())
            core_.run("tab.rename",
                      {{"tab", id}, {"name", name.toStdString()}});
    };
    connect(edit, &QLineEdit::editingFinished, this, finish);
    // Escape leaves the name as it was.
    auto *cancel = new QShortcut(QKeySequence(Qt::Key_Escape), edit);
    cancel->setContext(Qt::WidgetShortcut);
    connect(cancel, &QShortcut::activated, edit, [edit, done] {
        *done = true;
        edit->deleteLater();
    });
}

void MainWindow::refreshSheets()
{
    syncing_ = true;
    while (sheets_->count() > int(core_.tabs().size()))
        sheets_->removeTab(sheets_->count() - 1);
    int i = 0;
    for (const TabInfo &t : core_.tabs()) {
        if (i >= sheets_->count())
            sheets_->addTab(QString());
        sheets_->setTabText(i, displayName(t.name));
        sheets_->setTabData(i, QString::fromStdString(t.id));
        if (t.active)
            sheets_->setCurrentIndex(i);
        ++i;
    }
    sheets_->updateGeometry();
    syncing_ = false;
}

// @impl 0f87-6b19-fa5e-d130
QWidget *MainWindow::buildLayers()
{
    auto *list = new LayerList;
    layers_ = list;
    layers_->setObjectName("layers");
    layers_->setHeaderHidden(true);
    layers_->setColumnCount(2);
    layers_->setRootIsDecorated(false);
    layers_->setDragDropMode(QAbstractItemView::InternalMove);
    layers_->setEditTriggers(QAbstractItemView::DoubleClicked |
                             QAbstractItemView::EditKeyPressed);
    layers_->setContextMenuPolicy(Qt::CustomContextMenu);
    list->moved = [this](const std::string &id, int to) {
        core_.run("layer.move", {{"layer", id}, {"index", to}});
    };
    // The eye shows or hides; a click on the name makes it current.
    connect(layers_, &QTreeWidget::itemClicked, this,
            [this](QTreeWidgetItem *item, int column) {
                std::string id =
                    item->data(0, Qt::UserRole).toString().toStdString();
                const LayerInfo *l = core_.layer(id);
                if (!l)
                    return;
                if (column == 0)
                    core_.run("layer.setVisible",
                              {{"layer", id}, {"visible", !l->visible}});
                else if (!l->current)
                    core_.run("layer.setCurrent", {{"layer", id}});
            });
    connect(layers_, &QTreeWidget::itemChanged, this,
            [this](QTreeWidgetItem *item, int column) {
                if (syncing_ || column != 1)
                    return;
                std::string id =
                    item->data(0, Qt::UserRole).toString().toStdString();
                const LayerInfo *l = core_.layer(id);
                QString name = item->text(1).trimmed();
                if (l && !name.isEmpty() && name != displayName(l->name))
                    core_.run("layer.rename",
                              {{"layer", id}, {"name", name.toStdString()}});
                else
                    refreshLayers();
            });
    watchEdits(layers_);
    connect(layers_, &QWidget::customContextMenuRequested, this,
            [this](QPoint at) {
                if (QTreeWidgetItem *item = layers_->itemAt(at))
                    layerMenu(item->data(0, Qt::UserRole)
                                  .toString()
                                  .toStdString())
                        ->exec(layers_->viewport()->mapToGlobal(at));
            });
    auto *add = new QToolButton;
    add->setObjectName("addLayer");
    add->setIcon(dpIcon("add", IconStyle::Geometry));
    add->setAutoRaise(true);
    add->setToolTip(tr("New layer, on top"));
    connect(add, &QToolButton::clicked, this, &MainWindow::addLayer);
    auto *remove = new QToolButton;
    remove->setObjectName("deleteLayer");
    remove->setIcon(dpIcon("trash", IconStyle::Geometry));
    remove->setAutoRaise(true);
    remove->setToolTip(tr("Delete the current layer and what is on it"));
    connect(remove, &QToolButton::clicked, this, [this] {
        deleteLayer(core_.currentLayer().id);
    });
    auto *pane = new QWidget;
    auto *v = new QVBoxLayout(pane);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);
    auto *buttons = new QHBoxLayout;
    buttons->setContentsMargins(2, 2, 2, 2);
    buttons->addWidget(add);
    buttons->addWidget(remove);
    buttons->addStretch(1);
    v->addLayout(buttons);
    v->addWidget(layers_);
    return pane;
}

void MainWindow::refreshLayers()
{
    if (putOff(layers_, &MainWindow::refreshLayers))
        return;
    syncing_ = true;
    layers_->clear();
    for (const LayerInfo &l : core_.activeTab().layers) {
        auto *item = new QTreeWidgetItem;
        item->setData(0, Qt::UserRole, QString::fromStdString(l.id));
        item->setIcon(0, dpIcon(l.visible ? "eye" : "eyeOff",
                                IconStyle::Geometry));
        item->setToolTip(0, l.visible ? tr("Visible: click to hide")
                                      : tr("Hidden: click to show"));
        item->setText(1, displayName(l.name));
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable |
                       Qt::ItemIsEditable | Qt::ItemIsDragEnabled);
        if (!l.visible)
            item->setForeground(1, Qt::gray);
        if (l.current) {
            QFont f = item->font(1);
            f.setBold(true);
            item->setFont(1, f);
            item->setToolTip(1, tr("The current layer: new features go "
                                   "on it"));
        }
        layers_->addTopLevelItem(item);
        if (l.current)
            layers_->setCurrentItem(item, 1);
    }
    layers_->resizeColumnToContents(0);
    syncing_ = false;
}

void MainWindow::addLayer() { core_.run("layer.create"); }

// @impl 0f87-6b19-fa5e-d130
void MainWindow::deleteLayer(const std::string &layer)
{
    const TabInfo *t = core_.tabOfLayer(layer);
    if (!t)
        return;
    if (t->layers.size() == 1) {
        feedback_->setText(tr("A tab keeps at least one layer"));
        return;
    }
    runDeletion("layer.delete", {{"layer", layer}});
}

// @impl 0f87-6b19-fa5e-d130
void MainWindow::deleteTab(const std::string &tab)
{
    if (core_.tabs().size() == 1) {
        feedback_->setText(tr("A drawing keeps at least one tab"));
        return;
    }
    runDeletion("tab.delete", {{"tab", tab}});
}

QMenu *MainWindow::tabMenu(const std::string &tab)
{
    auto *menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->addAction(tr("Rename"), this, [this, tab] {
        for (int i = 0; i < sheets_->count(); ++i)
            if (sheets_->tabData(i).toString().toStdString() == tab)
                renameSheet(i);
    })->setObjectName("renameTab");
    menu->addAction(tr("New Layer"), this, [this, tab] {
        core_.run("layer.create", {{"tab", tab}});
    });
    menu->addSeparator();
    QAction *del = menu->addAction(tr("Delete Tab"), this,
                                   [this, tab] { deleteTab(tab); });
    del->setObjectName("deleteTab");
    del->setEnabled(core_.tabs().size() > 1);
    return menu;
}

QMenu *MainWindow::layerMenu(const std::string &layer)
{
    auto *menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    const LayerInfo *l = core_.layer(layer);
    const TabInfo *t = core_.tabOfLayer(layer);
    if (!l || !t)
        return menu;
    // @impl 0f87-6b19-fa5e-d130
    QAction *current = menu->addAction(tr("Make Current Layer"), this,
                                       [this, layer] {
                                           core_.run("layer.setCurrent",
                                                     {{"layer", layer}});
                                       });
    current->setObjectName("makeCurrent");
    current->setEnabled(!l->current || !t->active);
    QAction *shown = menu->addAction(tr("Visible"));
    shown->setCheckable(true);
    shown->setChecked(l->visible);
    connect(shown, &QAction::toggled, this, [this, layer](bool on) {
        core_.run("layer.setVisible", {{"layer", layer}, {"visible", on}});
    });
    menu->addAction(tr("Rename"), this, [this, layer] {
        if (core_.tabOfLayer(layer) != &core_.activeTab())
            core_.run("tab.activate",
                      {{"tab", core_.tabOfLayer(layer)->id}});
        leftTabs_->setCurrentWidget(layers_->parentWidget());
        for (int i = 0; i < layers_->topLevelItemCount(); ++i) {
            QTreeWidgetItem *item = layers_->topLevelItem(i);
            if (item->data(0, Qt::UserRole).toString().toStdString() ==
                layer)
                layers_->editItem(item, 1);
        }
    });
    menu->addSeparator();
    QAction *del = menu->addAction(tr("Delete Layer"), this,
                                   [this, layer] { deleteLayer(layer); });
    del->setObjectName("deleteLayer");
    del->setEnabled(t->layers.size() > 1);
    return menu;
}

// @impl 0f87-6b19-a995-59a9
void MainWindow::fillTree()
{
    tree_->clear();
    // @impl 0f87-6b19-dcd4-a891
    // A row: an icon for the type, its name in the tooltip.
    auto add = [](QTreeWidgetItem *parent, const Shape &s, IconStyle style) {
        auto *item = new QTreeWidgetItem(
            parent,
            {s.name.isEmpty() ? QString::fromStdString(s.id) : s.name});
        // @impl 0f87-6b23-d30e-854b
        // A door's is not a plain opening's.
        item->setIcon(0, dpIcon(s.isOpening()
                                    ? QString::fromStdString(s.prop("kind"))
                                    : s.type,
                                style));
        item->setToolTip(0, s.type);
        item->setData(0, Qt::UserRole, QString::fromStdString(s.id));
        item->setData(0, Qt::UserRole + 1, s.type);
        return item;
    };
    // A folder: not selectable, opened unless the user closed it.
    auto folder = [this](QTreeWidgetItem *parent, const QString &name,
                         const QString &key, const char *icon,
                         IconStyle style = IconStyle::Geometry) {
        auto *item = parent ? new QTreeWidgetItem(parent, {name})
                            : new QTreeWidgetItem(tree_, {name});
        item->setIcon(0, dpIcon(icon, style));
        item->setFlags(Qt::ItemIsEnabled);
        item->setData(0, Qt::UserRole + 2, key);
        item->setExpanded(!collapsed_.count(key));
        return item;
    };
    // @impl 0f87-6b19-e83a-3cd4
    // The frame first: Origin and the two axes, red; it is the
    // document's, in no tab.
    auto *top = tree_->invisibleRootItem();
    for (const Shape &s : core_.frames())
        add(top, s, IconStyle::Frame);
    // @impl 0f87-6b19-fa5e-d130
    // Then a folder per tab, a folder per layer in it, top first; the
    // current layer's folder highlighted.
    std::map<std::string, QTreeWidgetItem *> layerItems;
    for (const TabInfo &t : core_.tabs()) {
        QTreeWidgetItem *tab =
            folder(nullptr, displayName(t.name), folderKey("tab", t.id),
                   "tab");
        if (t.active) {
            QFont f = tab->font(0);
            f.setBold(true);
            tab->setFont(0, f);
        }
        for (const LayerInfo &l : t.layers) {
            QTreeWidgetItem *layer =
                folder(tab, displayName(l.name), folderKey("layer", l.id),
                       l.visible ? "layer" : "eyeOff");
            if (l.current) {
                QFont f = layer->font(0);
                f.setBold(true);
                layer->setFont(0, f);
                layer->setBackground(0, palette::currentLayer);
                layer->setToolTip(0, tr("The current layer"));
            }
            if (!l.visible)
                layer->setForeground(0, Qt::gray);
            layerItems[l.id] = layer;
        }
    }
    // @impl 0f87-6b1a-977c-1120
    // In a layer, its geometry and guides, then a Constraints folder and
    // an Annotations folder, each there when it holds something.
    std::map<std::pair<std::string, QString>, QTreeWidgetItem *> groups;
    auto parentOf = [&](const Shape &s) -> QTreeWidgetItem * {
        auto it = layerItems.find(s.layer);
        QTreeWidgetItem *layer = it == layerItems.end() ? top : it->second;
        if (s.role != "constraint" && s.role != "annotation")
            return layer;
        QTreeWidgetItem *&group = groups[{s.layer, s.role}];
        if (!group) {
            const bool constraints = s.role == "constraint";
            group = folder(layer == top ? nullptr : layer,
                           constraints ? tr("Constraints")
                                       : tr("Annotations"),
                           folderKey(constraints ? "constraints"
                                                 : "annotations",
                                     s.layer),
                           constraints ? "coincident" : "text",
                           constraints ? IconStyle::Constraint
                                       : IconStyle::Annotation);
        }
        return group;
    };
    std::vector<const Shape *> ordered;
    for (const char *role : {"", "constraint", "annotation"})
        for (const Shape &s : core_.shapes()) {
            const bool grouped =
                s.role == "constraint" || s.role == "annotation";
            if (*role ? s.role == role : !grouped)
                ordered.push_back(&s);
        }
    for (const Shape *shape : ordered) {
        const Shape &s = *shape;
        if (s.anonymous)
            continue;
        // A constraint's icon in the color of its state.
        IconStyle style = iconStyleOf(s.role);
        if (s.role == "constraint")
            style = core_.overConstrained(s.id) ? IconStyle::Over
                    : core_.groupFull(s.id)     ? IconStyle::Full
                                                : IconStyle::Constraint;
        if (!s.problem.isEmpty()) // an opening that does not fit
            style = IconStyle::Over;
        QTreeWidgetItem *item = add(parentOf(s), s, style);
        if (!s.problem.isEmpty())
            item->setToolTip(0, s.problem);
        if (!s.active || !core_.shown(s))
            item->setForeground(0, Qt::gray);
        // @impl 0f87-6b1c-26e7-1d6e
        // Its custom attributes, "name: value", when it is opened.
        for (const json &a : s.data.value("attributes", json::array())) {
            auto *child = new QTreeWidgetItem(
                item, {QString::fromStdString(a.value("name", "")) + ": " +
                       attributeText(a)});
            child->setFlags(Qt::ItemIsEnabled);
            child->setForeground(0, palette::disabled);
            child->setToolTip(0, QString::fromStdString(
                                     a.value("type", "")));
            child->setData(0, Qt::UserRole + 2, "attribute");
        }
        if (item->childCount() > 0)
            item->setExpanded(opened_.count(s.id) > 0);
        if (s.construction) {
            QFont f = item->font(0);
            f.setItalic(true);
            item->setFont(0, f);
        }
    }
}
