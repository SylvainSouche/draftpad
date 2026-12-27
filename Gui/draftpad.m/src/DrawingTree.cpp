// The drawing's tree: the frame, then a folder per tab, one per layer in
// it, and in a layer its geometry, its constraints and its annotations.
#include "Icons.h"
#include "MainWindow.h"
#include "Palette.h"
#include "ParamPanel.h"

#include <QTreeWidget>

#include <map>
#include <string>
#include <utility>
#include <vector>

using json = nlohmann::json;

namespace {

void emphasize(QTreeWidgetItem *item, void (QFont::*set)(bool))
{
    QFont f = item->font(0);
    (f.*set)(true);
    item->setFont(0, f);
}

// @impl 0f87-6b19-dcd4-a891
/// A row: an icon for the type, its name in the tooltip.
QTreeWidgetItem *addRow(QTreeWidgetItem *parent, const Shape &s,
                        IconStyle style)
{
    const QString id = QString::fromStdString(s.id);
    auto *item =
        new QTreeWidgetItem(parent, {s.name.isEmpty() ? id : s.name});
    // @impl 0f87-6b23-d30e-854b
    // A door's is not a plain opening's.
    item->setIcon(0, dpIcon(s.isOpening()
                                ? QString::fromStdString(s.prop("kind"))
                                : s.type,
                            style));
    item->setToolTip(0, s.type);
    item->setData(0, Qt::UserRole, id);
    item->setData(0, Qt::UserRole + 1, s.type);
    return item;
}

bool grouped(const Shape &s)
{
    return s.role == "constraint" || s.role == "annotation";
}

/// Geometry and guides, then constraints, then annotations.
std::vector<const Shape *> byRole(const std::vector<Shape> &shapes)
{
    std::vector<const Shape *> ordered;
    for (const char *role : {"", "constraint", "annotation"})
        for (const Shape &s : shapes)
            if (!s.anonymous && (*role ? s.role == role : !grouped(s)))
                ordered.push_back(&s);
    return ordered;
}

/// The icon of a feature: a constraint's in the color of its state.
IconStyle iconOf(const Core &core, const Shape &s)
{
    if (!s.problem.isEmpty()) // an opening that does not fit
        return IconStyle::Over;
    if (s.role != "constraint")
        return iconStyleOf(s.role);
    return core.overConstrained(s.id) ? IconStyle::Over
           : core.groupFull(s.id)     ? IconStyle::Full
                                      : IconStyle::Constraint;
}

/// The key of a folder of the tree, as collapsed_ keeps it.
QString folderKey(const char *kind, const std::string &id)
{
    return QString(kind) + ":" + QString::fromStdString(id);
}

} // namespace

/// A folder: not selectable, opened unless the user closed it.
QTreeWidgetItem *MainWindow::addFolder(QTreeWidgetItem *parent,
                                       const QString &name,
                                       const QString &key, const char *icon,
                                       IconStyle style)
{
    auto *item = parent ? new QTreeWidgetItem(parent, {name})
                        : new QTreeWidgetItem(tree_, {name});
    item->setIcon(0, dpIcon(icon, style));
    item->setFlags(Qt::ItemIsEnabled);
    item->setData(0, Qt::UserRole + 2, key);
    item->setExpanded(!collapsed_.count(key));
    return item;
}

// @impl 0f87-6b19-fa5e-d130
/// A folder per tab, a folder per layer in it, top first; the current
/// layer's highlighted. Returns the layers' by id.
std::map<std::string, QTreeWidgetItem *> MainWindow::addLayerFolders()
{
    std::map<std::string, QTreeWidgetItem *> folders;
    for (const TabInfo &t : core_.tabs()) {
        QTreeWidgetItem *tab =
            addFolder(nullptr, displayName(t.name), folderKey("tab", t.id),
                      "tab", IconStyle::Geometry);
        if (t.active)
            emphasize(tab, &QFont::setBold);
        for (const LayerInfo &l : t.layers) {
            QTreeWidgetItem *layer = addFolder(
                tab, displayName(l.name), folderKey("layer", l.id),
                l.visible ? "layer" : "eyeOff", IconStyle::Geometry);
            if (l.current) {
                emphasize(layer, &QFont::setBold);
                layer->setBackground(0, palette::currentLayer);
                layer->setToolTip(0, tr("The current layer"));
            }
            if (!l.visible)
                layer->setForeground(0, Qt::gray);
            folders[l.id] = layer;
        }
    }
    return folders;
}

// @impl 0f87-6b1a-977c-1120
/// The Constraints or the Annotations folder of a layer.
QTreeWidgetItem *MainWindow::addRoleFolder(QTreeWidgetItem *layer,
                                           const Shape &s)
{
    if (s.role == "constraint")
        return addFolder(layer, tr("Constraints"),
                         folderKey("constraints", s.layer), "coincident",
                         IconStyle::Constraint);
    return addFolder(layer, tr("Annotations"),
                     folderKey("annotations", s.layer), "text",
                     IconStyle::Annotation);
}

/// A feature's row, and under it its attributes.
void MainWindow::addFeature(QTreeWidgetItem *parent, const Shape &s)
{
    QTreeWidgetItem *item = addRow(parent, s, iconOf(core_, s));
    if (!s.problem.isEmpty())
        item->setToolTip(0, s.problem);
    if (!s.active || !core_.shown(s))
        item->setForeground(0, Qt::gray);
    if (s.construction)
        emphasize(item, &QFont::setItalic);
    // @impl 0f87-6b1c-26e7-1d6e
    // Its custom attributes, "name: value", when it is opened.
    const json attributes = s.data.value("attributes", json::array());
    for (const json &a : attributes) {
        auto *child = new QTreeWidgetItem(
            item, {QString::fromStdString(a.value("name", "")) + ": " +
                   params_->attributeText(a)});
        child->setFlags(Qt::ItemIsEnabled);
        child->setForeground(0, palette::disabled);
        child->setToolTip(0, QString::fromStdString(a.value("type", "")));
        child->setData(0, Qt::UserRole + 2, "attribute");
    }
    if (item->childCount() > 0)
        item->setExpanded(opened_.count(s.id) > 0);
}

// @impl 0f87-6b19-a995-59a9
void MainWindow::fillTree()
{
    tree_->clear();
    // @impl 0f87-6b19-e83a-3cd4
    // The frame first: Origin and the two axes, red; it is the
    // document's, in no tab.
    QTreeWidgetItem *top = tree_->invisibleRootItem();
    for (const Shape &s : core_.frames())
        addRow(top, s, IconStyle::Frame);
    const auto layers = addLayerFolders();
    // The constraints' and annotations' folders, each there when it
    // holds something.
    std::map<std::pair<std::string, QString>, QTreeWidgetItem *> groups;
    for (const Shape *s : byRole(core_.shapes())) {
        const auto it = layers.find(s->layer);
        QTreeWidgetItem *layer = it == layers.end() ? nullptr : it->second;
        if (!grouped(*s)) {
            addFeature(layer ? layer : top, *s);
            continue;
        }
        QTreeWidgetItem *&group = groups[{s->layer, s->role}];
        if (!group)
            group = addRoleFolder(layer, *s);
        addFeature(group, *s);
    }
}
