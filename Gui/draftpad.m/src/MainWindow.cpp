#include "MainWindow.h"
#include "DeletionPanel.h"
#include "Icons.h"
#include "Palette.h"
#include "Settings.h"
#include "Symbols.h"

#include <dp/Units.h>

#include <QAction>
#include <QActionGroup>
#include <QEvent>
#include <QApplication>
#include <QCloseEvent>
#include <QColorDialog>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QSettings>
#include <QSplitter>
#include <QStatusBar>
#include <QStyledItemDelegate>
#include <QTabBar>
#include <QTabWidget>
#include <QTableWidget>
#include <QToolBar>
#include <QToolButton>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <set>
#include <tuple>
#include <utility>

using json = nlohmann::json;

namespace {

QString valueText(const json &v)
{
    if (v.is_number_float())
        return QString::number(v.get<double>(), 'g', 10);
    if (v.is_string())
        return QString::fromStdString(v.get<std::string>());
    return QString::fromStdString(v.dump());
}

/// A row of the parameter editor: its label, its value, and what
/// editing the value changes (nothing: read-only).
QTableWidgetItem *addRow(QTableWidget &t, const QString &k,
                         const QString &v = QString(),
                         const QString &edits = QString())
{
    int r = t.rowCount();
    t.insertRow(r);
    auto *key = new QTableWidgetItem(k);
    key->setFlags(key->flags() & ~Qt::ItemIsEditable);
    auto *value = new QTableWidgetItem(v);
    value->setData(Qt::UserRole, edits);
    value->setData(Qt::UserRole + 1, v);
    if (edits.isEmpty())
        value->setFlags(value->flags() & ~Qt::ItemIsEditable);
    t.setItem(r, 0, key);
    t.setItem(r, 1, value);
    return value;
}

/// A section's title row, across both columns unless the value column
/// is to hold buttons.
void addSection(QTableWidget &t, const QString &title, bool span = true)
{
    int r = t.rowCount();
    t.insertRow(r);
    auto *item = new QTableWidgetItem(title);
    QFont f = item->font();
    f.setBold(true);
    item->setFont(f);
    item->setFlags(Qt::ItemIsEnabled);
    t.setItem(r, 0, item);
    auto *rest = new QTableWidgetItem;
    rest->setFlags(Qt::ItemIsEnabled);
    t.setItem(r, 1, rest);
    if (span)
        t.setSpan(r, 0, 1, 2);
}

/// What the user calls an attribute type.
const std::vector<std::pair<const char *, const char *>> kTypes = {
    {"integer", QT_TRANSLATE_NOOP("MainWindow", "integer")},
    {"real", QT_TRANSLATE_NOOP("MainWindow", "real number")},
    {"length", QT_TRANSLATE_NOOP("MainWindow", "length")},
    {"angle", QT_TRANSLATE_NOOP("MainWindow", "angle")},
    {"boolean", QT_TRANSLATE_NOOP("MainWindow", "yes/no")},
    {"text", QT_TRANSLATE_NOOP("MainWindow", "text")}};

QString typeName(const std::string &type)
{
    for (const auto &[t, name] : kTypes)
        if (type == t)
            return QCoreApplication::translate("MainWindow", name);
    return QString::fromStdString(type);
}

} // namespace

namespace {

/// Opens a status bar button's menu upward, above the button, wherever
/// the window is on the screen.
class DropUp : public QObject {
public:
    explicit DropUp(QToolButton *button) : QObject(button), button_(button)
    {
        button->menu()->installEventFilter(this);
    }

    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::Show) {
            auto *menu = static_cast<QMenu *>(watched);
            QPoint at = button_->mapToGlobal(QPoint(0, 0));
            menu->move(at.x(), at.y() - menu->sizeHint().height());
        }
        return false;
    }

private:
    QToolButton *button_;
};

} // namespace

MainWindow::MainWindow(Core &core, QWidget *parent)
    : QMainWindow(parent), core_(core)
{
    viewer_ = new Viewer(core_, this);

    // @impl 0f87-6b19-a995-59a9
    // The left pane: the feature tree and the Layers pane, as tabs, the
    // parameter editor below them.
    tree_ = new QTreeWidget;
    tree_->setObjectName("tree");
    tree_->setHeaderHidden(true);
    tree_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    leftTabs_ = new QTabWidget;
    leftTabs_->setObjectName("leftTabs");
    leftTabs_->setDocumentMode(true);
    leftTabs_->addTab(tree_, dpIcon("tree", IconStyle::Geometry),
                      tr("Features"));
    leftTabs_->addTab(buildLayers(), dpIcon("layers", IconStyle::Geometry),
                      tr("Layers"));
    params_ = new QTableWidget(0, 2);
    params_->setHorizontalHeaderLabels({tr("Parameter"), tr("Value")});
    params_->horizontalHeader()->setStretchLastSection(true);
    params_->verticalHeader()->hide();
    params_->setEditTriggers(QAbstractItemView::DoubleClicked |
                             QAbstractItemView::EditKeyPressed |
                             QAbstractItemView::AnyKeyPressed);
    auto *left = new QSplitter(Qt::Vertical);
    left->addWidget(leftTabs_);
    left->addWidget(params_);
    left->setStretchFactor(0, 3);
    left->setStretchFactor(1, 2);
    // The viewer, the drawing's tabs below it.
    auto *canvas = new QWidget;
    auto *column = new QVBoxLayout(canvas);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    column->addWidget(viewer_, 1);
    column->addWidget(buildSheets());
    auto *split = new QSplitter;
    split->addWidget(left);
    split->addWidget(canvas);
    split->setStretchFactor(1, 1);
    split->setSizes({240, 800});
    setCentralWidget(split);

    // @impl 0f87-6b19-a995-59a9
    // The status bar, left to right: feedback, what is under the mouse,
    // the command's message, the mouse position, scale, units.
    feedback_ = new QLabel;
    hovered_ = new QLabel;
    prompt_ = new QLabel;
    position_ = new QLabel;
    // @impl 0f87-6b1a-4b77-d8f3
    scale_ = new QToolButton;
    scale_->setObjectName("scale");
    scale_->setAutoRaise(true);
    scale_->setPopupMode(QToolButton::InstantPopup);
    scale_->setMenu(new QMenu(scale_));
    scale_->setToolTip(tr("The scale of the view on paper: choose one"));
    connect(scale_->menu(), &QMenu::aboutToShow, this,
            &MainWindow::fillScales);
    // @impl 0f87-6b1a-6f21-b251
    units_ = new QToolButton;
    units_->setObjectName("units");
    units_->setAutoRaise(true);
    units_->setPopupMode(QToolButton::InstantPopup);
    units_->setMenu(new QMenu(units_));
    units_->setToolTip(tr("The unit system and the length unit of the "
                          "drawing: choose them"));
    connect(units_->menu(), &QMenu::aboutToShow, this,
            &MainWindow::fillUnits);
    new DropUp(units_);
    new DropUp(scale_);
    position_->setMinimumWidth(160);
    statusBar()->addWidget(feedback_, 2);
    statusBar()->addWidget(hovered_, 1);
    statusBar()->addWidget(prompt_, 3);
    statusBar()->addPermanentWidget(position_);
    statusBar()->addPermanentWidget(scale_);
    statusBar()->addPermanentWidget(units_);

    buildMenus();
    applyRenderer();

    connect(&core_, &Core::changed, this, &MainWindow::refresh);
    // @impl 0f87-6b19-b5f8-d7f9
    connect(&core_, &Core::changed, this, [this] {
        if (core_.overCount() > 0)
            feedback_->setText(
                tr("Over-constrained: %n constraint(s) in red cannot hold",
                   nullptr, int(core_.overCount())));
    });
    connect(&core_, &Core::failed, this, [this](const QString &m) {
        feedback_->setText(m);
    });
    connect(viewer_, &Viewer::hovered, hovered_, &QLabel::setText);
    connect(viewer_, &Viewer::moved, this, [this](QPointF w) {
        // As many decimals as a pixel is worth.
        int d = std::clamp(int(std::ceil(-std::log10(
                               1 / viewer_->view().scale))), 0, 6);
        position_->setText(QString("x %1  y %2")
                               .arg(w.x(), 0, 'f', d)
                               .arg(w.y(), 0, 'f', d));
    });
    connect(viewer_, &Viewer::prompt, prompt_, &QLabel::setText);
    connect(viewer_, &Viewer::viewChanged, this, &MainWindow::updateStatus);
    connect(viewer_, &Viewer::toolChanged, this, [this] {
        for (auto &[key, a] : keyed_)
            a->setChecked(key == viewer_->toolKey());
    });
    connect(viewer_, &Viewer::contextMenuAsked, this,
            [this](const std::string &id, QPoint at) {
                contextMenu(id)->exec(at);
            });
    tree_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(tree_, &QWidget::customContextMenuRequested, this,
            [this](QPoint at) {
                QTreeWidgetItem *item = tree_->itemAt(at);
                if (!item)
                    return;
                QPoint global = tree_->viewport()->mapToGlobal(at);
                QString folder = item->data(0, Qt::UserRole + 2).toString();
                if (folder.startsWith("tab:"))
                    tabMenu(folder.mid(4).toStdString())->exec(global);
                else if (folder.startsWith("layer:"))
                    layerMenu(folder.mid(6).toStdString())->exec(global);
                else if (!folder.isEmpty())
                    return; // Constraints, Annotations: no menu
                else
                    contextMenu(item->data(0, Qt::UserRole)
                                    .toString()
                                    .toStdString())
                        ->exec(global);
            });
    // The folders the user closes stay closed; the features opened to
    // show their attributes stay open.
    connect(tree_, &QTreeWidget::itemCollapsed, this,
            [this](QTreeWidgetItem *item) {
                if (syncing_)
                    return;
                std::string id =
                    item->data(0, Qt::UserRole).toString().toStdString();
                if (!id.empty())
                    opened_.erase(id);
                else
                    collapsed_.insert(
                        item->data(0, Qt::UserRole + 2).toString());
            });
    connect(tree_, &QTreeWidget::itemExpanded, this,
            [this](QTreeWidgetItem *item) {
                if (syncing_)
                    return;
                std::string id =
                    item->data(0, Qt::UserRole).toString().toStdString();
                if (!id.empty())
                    opened_.insert(id);
                else
                    collapsed_.erase(
                        item->data(0, Qt::UserRole + 2).toString());
            });
    // @impl 0f87-6b19-b088-ecd0
    // One selection set, made in the view or in the tree.
    connect(tree_, &QTreeWidget::itemSelectionChanged, this, [this] {
        if (syncing_)
            return;
        // Keeps the order things were selected in, and what the tree
        // does not show (anonymous points).
        std::vector<std::string> sel;
        std::set<std::string> inTree;
        for (QTreeWidgetItem *i : tree_->selectedItems())
            inTree.insert(i->data(0, Qt::UserRole).toString().toStdString());
        for (const std::string &id : core_.selection()) {
            const Shape *s = core_.shape(id);
            if (inTree.erase(id) || (s && s->anonymous))
                sel.push_back(id);
        }
        sel.insert(sel.end(), inTree.begin(), inTree.end());
        core_.setSelection(sel);
    });
    connect(&core_, &Core::selectionChanged, this, [this] {
        syncTreeSelection();
        showParams();
        bool any = !core_.selectedFeatures().empty();
        for (QAction *a : {cut_, copy_, delete_, duplicate_})
            a->setEnabled(any);
        zoomSel_->setEnabled(!core_.selection().empty());
        hideShow_->setEnabled(any);
    });
    connect(params_, &QTableWidget::itemChanged, this,
            &MainWindow::paramEdited);
    watchEdits(params_);
    // @impl 0f87-6b1c-26e7-0de1
    // An attribute's menu: delete it, change its type; add another.
    params_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(params_, &QWidget::customContextMenuRequested, this,
            [this](QPoint at) {
                if (!params_->findChild<QToolButton *>("addAttribute"))
                    return;
                if (QTableWidgetItem *i = params_->itemAt(at))
                    params_->setCurrentCell(i->row(), 0);
                const std::string id = core_.selection().front();
                const QString name = currentAttribute();
                QMenu menu;
                if (!name.isEmpty()) {
                    const std::string n = name.toStdString();
                    menu.addAction(tr("Delete attribute %1").arg(name),
                                   this, [this, id, n] {
                                       core_.run("attribute.delete",
                                                 {{"id", id}, {"name", n}});
                                   });
                    QMenu *types = menu.addMenu(tr("Type"));
                    const Shape *s = core_.shape(id);
                    std::string now;
                    for (const json &a :
                         s->data.value("attributes", json::array()))
                        if (a.value("name", "") == n)
                            now = a.value("type", "");
                    for (const auto &[t, label] : kTypes) {
                        const std::string type = t;
                        QAction *a = types->addAction(
                            tr(label), this, [this, id, n, type] {
                                core_.run("attribute.set", {{"id", id},
                                                            {"name", n},
                                                            {"type", type}});
                            });
                        a->setCheckable(true);
                        a->setChecked(type == now);
                    }
                    menu.addSeparator();
                }
                menu.addAction(tr("Add attribute..."), this,
                               &MainWindow::addAttribute);
                menu.exec(params_->viewport()->mapToGlobal(at));
            });
    connect(params_, &QTableWidget::currentCellChanged, this, [this] {
        if (auto *b = params_->findChild<QToolButton *>("removeAttribute"))
            b->setEnabled(!currentAttribute().isEmpty());
    });
    // Escape, or another selection, gives up replacing an input.
    auto stopReplacing = [this] {
        if (!replacing_)
            return;
        replacing_ = false;
        viewer_->picker = nullptr;
        prompt_->clear();
    };
    connect(viewer_, &Viewer::escaped, this, stopReplacing);
    connect(&core_, &Core::selectionChanged, this, stopReplacing);
    connect(params_, &QTableWidget::cellDoubleClicked, this,
            [this](int r, int c) {
                QTableWidgetItem *item = params_->item(r, 1);
                QString edits =
                    item ? item->data(Qt::UserRole).toString() : QString();
                if (c == 1 && edits.startsWith("ref:"))
                    replaceInput(edits.mid(4).toInt());
            });
    // @impl 0f87-6b1c-3f2d-be22
    // The symbol libraries the user added before.
    for (const QString &path : loadSymbolLibraries(core_))
        feedback_->setText(
            tr("The symbol library %1 could not be added").arg(path));
    setIconSize(QSize(22, 22));
    resize(1200, 800);
    refresh();
}

void MainWindow::buildMenus()
{
    // @impl 0f87-6b19-a995-59a9
    QMenu *file = menuBar()->addMenu(tr("&File"));
    // @impl 0f87-6b1a-4e71-9b27
    // The standard toolbar: file, history, clipboard.
    QToolBar *standard = addToolBar(tr("Standard"));
    standard->setObjectName("standard");
    auto withIcon = [](QAction *a, const char *icon, const QString &tip) {
        a->setIcon(dpIcon(icon, IconStyle::Geometry));
        a->setToolTip(tip);
        return a;
    };
    QAction *newFile = file->addAction(tr("&New"), QKeySequence::New);
    connect(newFile, &QAction::triggered, this, [this] {
        if (letGo()) // @impl 0f87-6b1a-783f-f0ed
            core_.run("document.new",
                      {{"unit", ViewSettings::current().unit.toStdString()}});
    });
    QAction *open = file->addAction(tr("&Open..."), QKeySequence::Open);
    connect(open, &QAction::triggered, this, [this] {
        QString path = QFileDialog::getOpenFileName(
            this, tr("Open a drawing"), QString(),
            tr("Drawings (*.json);;All files (*)"));
        if (!path.isEmpty())
            openFile(path);
    });
    // @impl 0f87-6b20-1f08-9f13
    // Open Recent: filled when it shows, so it is always the list as
    // saved.
    QMenu *recent = file->addMenu(tr("Open &Recent"));
    recent->setObjectName("recent");
    connect(recent, &QMenu::aboutToShow, this, [this, recent] {
        recent->clear();
        QStringList paths = recentFiles();
        for (int i = 0; i < paths.size(); ++i) {
            QString path = paths[i];
            QString name = QFileInfo(path).fileName();
            name.replace("&", "&&");
            QAction *a = recent->addAction(
                QString("&%1 %2").arg(i + 1).arg(name), this, [this, path] {
                    if (!openFile(path) && !QFileInfo::exists(path))
                        forgetRecentFile(path);
                });
            a->setToolTip(QDir::toNativeSeparators(path));
            a->setStatusTip(QDir::toNativeSeparators(path));
        }
        if (paths.isEmpty())
            recent->addAction(tr("No recent drawings"))->setEnabled(false);
        recent->addSeparator();
        recent->addAction(tr("&Clear Menu"), this, [] { clearRecentFiles(); })
            ->setEnabled(!paths.isEmpty());
    });
    QAction *save = file->addAction(tr("&Save"), QKeySequence::Save, this,
                                    [this] { saveFile(); });
    standard->addAction(withIcon(newFile, "new", tr("New drawing")));
    standard->addAction(withIcon(open, "open", tr("Open a drawing")));
    standard->addAction(withIcon(save, "save", tr("Save the drawing")));
    standard->addSeparator();
    file->addAction(tr("Save &As..."), QKeySequence::SaveAs, this, [this] {
        QString path = QFileDialog::getSaveFileName(
            this, tr("Save the drawing as"), core_.path(),
            tr("Drawings (*.json)"));
        if (!path.isEmpty())
            saveFile(path);
    });
    // @impl 0f87-6b20-2726-41f3
    file->addSeparator();
    file->addAction(tr("Export &PDF..."), this, [this] { askExportPdf(); })
        ->setObjectName("exportPdf");
    file->addAction(tr("&Print..."), QKeySequence::Print, this,
                    [this] { printDrawing(); })
        ->setObjectName("print");
    file->addSeparator();
    file->addAction(tr("&Close"), QKeySequence::Close, this, [this] {
        if (letGo())
            core_.run("document.close");
    });
    file->addSeparator();
    file->addAction(tr("E&xit"), QKeySequence::Quit, this,
                    [this] { close(); });

    QMenu *edit = menuBar()->addMenu(tr("&Edit"));
    undo_ = edit->addAction(tr("&Undo"), QKeySequence::Undo, this,
                            [this] { core_.run("edit.undo"); });
    undo_->setObjectName("undo");
    redo_ = edit->addAction(tr("&Redo"), QKeySequence::Redo, this,
                            [this] { core_.run("edit.redo"); });
    edit->addSeparator();
    auto ids = [this] {
        json v = json::array();
        for (const std::string &id : core_.selectedFeatures())
            v.push_back(id);
        return v;
    };
    // @impl 0f87-6b19-fa5e-d130
    // Cut is a deletion: what depends on it is asked about.
    cut_ = edit->addAction(tr("Cu&t"), QKeySequence::Cut, this, [this, ids] {
        runDeletion("edit.cut", {{"ids", ids()}},
                    [this] { core_.setSelection({}); });
    });
    copy_ = edit->addAction(tr("&Copy"), QKeySequence::Copy, this,
                            [this, ids] {
                                core_.run("edit.copy", {{"ids", ids()}});
                            });
    paste_ = edit->addAction(tr("&Paste"), QKeySequence::Paste, this, [this] {
        // Pasted things are selected, to be moved or used at once.
        if (auto r = core_.run("edit.paste")) {
            std::vector<std::string> made;
            for (const json &f : (*r)["created"])
                made.push_back(f.is_object() ? f["id"].get<std::string>()
                                             : f.get<std::string>());
            core_.setSelection(made);
        }
    });
    // @impl 0f87-6b19-fc44-7cc4
    // Duplicate: a copy moved by 5% of the view, right and down,
    // selected to be moved on.
    duplicate_ = edit->addAction(tr("&Duplicate"),
                                 QKeySequence(Qt::CTRL | Qt::Key_D), this,
                                 [this, ids] {
        double dx = 0.05 * viewer_->width() / viewer_->view().scale;
        double dy = -0.05 * viewer_->height() / viewer_->view().scale;
        if (auto r = core_.run("edit.duplicate",
                               {{"ids", ids()}, {"offset", {dx, dy}}})) {
            std::vector<std::string> made;
            for (const json &f : (*r)["created"])
                made.push_back(f.is_object() ? f["id"].get<std::string>()
                                             : f.get<std::string>());
            core_.setSelection(made);
        }
    });
    duplicate_->setObjectName("duplicate");
    duplicate_->setIcon(dpIcon("duplicate", IconStyle::Geometry));
    duplicate_->setToolTip(tr("Duplicate: copies the selection, without "
                              "its constraints, a little right and down"));
    // Delete is no item of the Edit menu, only a key.
    delete_ = new QAction(tr("Delete"), this);
    delete_->setShortcuts({QKeySequence::Delete, Qt::Key_Backspace});
    connect(delete_, &QAction::triggered, this, &MainWindow::deleteSelection);
    addAction(delete_);
    for (QAction *a : {cut_, copy_, delete_, duplicate_})
        a->setEnabled(false);
    cut_->setObjectName("cut");
    copy_->setObjectName("copy");
    paste_->setObjectName("paste");
    delete_->setObjectName("delete");
    standard->addAction(withIcon(undo_, "undo", tr("Undo")));
    standard->addAction(withIcon(redo_, "redo", tr("Redo")));
    standard->addSeparator();
    standard->addAction(withIcon(cut_, "cutClip", tr("Cut")));
    standard->addAction(withIcon(copy_, "copy", tr("Copy")));
    standard->addAction(withIcon(paste_, "paste", tr("Paste")));
    delete_->setIcon(dpIcon("trash", IconStyle::Geometry));

    QMenu *view = menuBar()->addMenu(tr("&View"));
    QAction *fitAll =
        view->addAction(tr("&Fit All In"), QKeySequence(Qt::Key_F), viewer_,
                        [this] { viewer_->reframe(); });
    fitAll->setObjectName("fitAll");
    fitAll->setIcon(dpIcon("reframe", IconStyle::Geometry));
    zoomSel_ = view->addAction(tr("&Zoom on Selection"),
                               QKeySequence(Qt::SHIFT | Qt::Key_F), viewer_,
                               [this] { viewer_->zoomOnSelection(); });
    zoomSel_->setEnabled(false);
    zoomSel_->setIcon(dpIcon("zoomSelection", IconStyle::Geometry));
    view->addSeparator();
    undoView_ = view->addAction(tr("Undo &View Change"),
                                QKeySequence(Qt::ALT | Qt::Key_Left),
                                viewer_, [this] { viewer_->undoView(); });
    redoView_ = view->addAction(tr("Redo View C&hange"),
                                QKeySequence(Qt::ALT | Qt::Key_Right),
                                viewer_, [this] { viewer_->redoView(); });
    undoView_->setObjectName("undoView");
    undoView_->setIcon(dpIcon("viewBack", IconStyle::Geometry));
    redoView_->setObjectName("redoView");
    redoView_->setIcon(dpIcon("viewForward", IconStyle::Geometry));
    // @impl 0f87-6b1a-a49c-c727
    // Hide/Show switches each selected element between the shown world
    // and the hidden one; the view shows one world at a time, the hidden
    // layers or not, the other tabs' geometry or not.
    view->addSeparator();
    hideShow_ = view->addAction(tr("&Hide/Show"), this, [this] {
        std::vector<std::string> ids = core_.selectedFeatures();
        if (ids.empty())
            return;
        core_.setSelection({});
        core_.run("feature.hide", {{"ids", ids}});
    });
    hideShow_->setObjectName("hideShow");
    hideShow_->setIcon(dpIcon("hideShow", IconStyle::Geometry));
    hideShow_->setToolTip(tr("Hide/Show: the selected elements go to the "
                             "other world, the hidden one or the shown one"));
    hideShow_->setEnabled(false);
    auto showing = [this, view](const QString &text, const char *name,
                                const char *icon, const QString &tip,
                                bool Core::Showing::*flag) {
        QAction *a = view->addAction(text);
        a->setObjectName(name);
        a->setIcon(dpIcon(icon, IconStyle::Geometry));
        a->setToolTip(tip);
        a->setCheckable(true);
        a->setChecked(core_.showing().*flag);
        connect(a, &QAction::toggled, this, [this, flag](bool on) {
            Core::Showing s = core_.showing();
            s.*flag = on;
            core_.setShowing(s);
        });
        return a;
    };
    QAction *swap = showing(tr("Show the Hidden &World"), "hiddenWorld",
                            "swapSpace",
                            tr("The hidden elements, or the shown ones"),
                            &Core::Showing::hidden);
    QAction *allLayers = showing(tr("Show &All Layers"), "allLayers",
                                 "allLayers",
                                 tr("The hidden layers too"),
                                 &Core::Showing::allLayers);
    QAction *otherTabs = showing(tr("Show &Other Tabs"), "otherTabs",
                                 "otherTabs",
                                 tr("Other tabs' geometry, faint, to snap "
                                    "to"),
                                 &Core::Showing::otherTabs);
    QToolBar *viewing = addToolBar(tr("View"));
    viewing->setObjectName("viewBar");
    for (QAction *a : {fitAll, undoView_, redoView_})
        viewing->addAction(a);
    viewing->addSeparator();
    for (QAction *a : {hideShow_, swap, allLayers, otherTabs})
        viewing->addAction(a);
    view->addSeparator();
    view->addAction(tr("&Scale..."), this, [this] {
        scale_->showMenu();
    });
    view->addAction(tr("&Units..."), this, [this] {
        units_->showMenu();
    });
    QAction *settings = view->addAction(tr("Se&ttings..."), this, [this] {
        if (editSettings(this))
            applyRenderer();
    });
    settings->setObjectName("settings");
    // @impl 0f87-6b22-5a9a-6a83
    QAction *styles = new QAction(tr("St&yles..."), this);
    styles->setObjectName("styles");
    styles->setIcon(dpIcon("styles", IconStyle::Geometry));
    styles->setToolTip(tr("How each kind of entity is drawn by default, on "
                          "the screen and in print"));
    connect(styles, &QAction::triggered, this, [this] {
        editStyles(this, [this] { viewer_->update(); });
        showParams(); // the default color there
    });
    view->insertAction(settings, styles);
    settings->setIcon(dpIcon("settings", IconStyle::Geometry));

    // @impl 0f87-6b19-e55e-79df
    // The Select command, in a toolbar of its own and the Edit menu:
    // on by default, and again when another command ends; it selects
    // and drags.
    QToolBar *selecting = addToolBar(tr("Selection"));
    selecting->setObjectName("selection");
    QAction *selectAction = new QAction(tr("Select"), this);
    selectAction->setObjectName("select");
    selectAction->setIcon(dpIcon("select", IconStyle::Geometry));
    selectAction->setCheckable(true);
    selectAction->setChecked(true);
    selectAction->setToolTip(tr("Select: click to select, shift or "
                                "control to add; drag to move"));
    selectAction->setStatusTip(selectAction->toolTip());
    connect(selectAction, &QAction::triggered, this, [this] {
        viewer_->setTool(Viewer::Tool::Select);
        viewer_->setFocus();
    });
    selecting->addAction(selectAction);
    edit->addSeparator();
    edit->addAction(selectAction);
    keyed_["select"] = selectAction;

    // @impl 0f87-6b19-a995-dd7a
    // The feature toolbar, and the Geometry menu with the same
    // commands: a click runs one once, a double click keeps it on.
    QMenu *geometry = menuBar()->addMenu(tr("&Geometry"));
    QToolBar *features = addToolBar(tr("Features"));
    features->setObjectName("features");
    auto *actions = new QActionGroup(this);
    actions->setExclusionPolicy(QActionGroup::ExclusionPolicy::None);
    // @impl 0f87-6b19-fc44-7cc4
    // A third toolbar, the geometric operations, and their group in the
    // Geometry menu.
    QToolBar *operations = addToolBar(tr("Operations"));
    operations->setObjectName("operations");
    geometry->addSection(tr("Create"));
    auto addTool = [&](QToolBar *bar, Viewer::Tool tool, const char *key,
                       const QString &name, const QString &what) {
        QAction *a = new QAction(name, this);
        a->setObjectName(key);
        a->setIcon(dpIcon(key, IconStyle::Geometry));
        a->setCheckable(true);
        a->setToolTip(name + ": " + what +
                      tr(" (click once for one, twice to keep it on; "
                         "Escape ends)"));
        a->setStatusTip(a->toolTip());
        connect(a, &QAction::triggered, this, [this, tool] {
            viewer_->setTool(tool, false);
            viewer_->setFocus();
        });
        actions->addAction(a);
        bar->addAction(a);
        geometry->addAction(a);
        QWidget *button = bar->widgetForAction(a);
        button->installEventFilter(this);
        keepOn_[button] = [this, tool] { viewer_->setTool(tool, true); };
        tools_[tool] = a;
        keyed_[key] = a;
    };
    addTool(features, Viewer::Tool::Point, "point", tr("Point"),
            tr("a point where you click"));
    addTool(features, Viewer::Tool::Line, "line", tr("Line"),
            tr("a segment between two points"));
    addTool(features, Viewer::Tool::Circle, "circle", tr("Circle"),
            tr("its center, then a point on it"));
    addTool(features, Viewer::Tool::Arc, "arc", tr("Arc"),
            tr("its center, its start, its end, counterclockwise"));
    addTool(features, Viewer::Tool::Polyline, "polyline", tr("Polyline"),
            tr("connected segments, and arcs where you drag"));
    geometry->addSection(tr("Operations"));
    addTool(operations, Viewer::Tool::Split, "split", tr("Split"),
            tr("cuts a line, circle or arc where you click on it"));
    addTool(operations, Viewer::Tool::Cut, "cut", tr("Cut"),
            tr("cuts a line, circle or arc where another crosses it"));
    addTool(operations, Viewer::Tool::Relimit, "relimit", tr("Relimit"),
            tr("cuts, and keeps the part you click"));
    addTool(operations, Viewer::Tool::Symmetry, "symmetry", tr("Symmetry"),
            tr("copies features about an axis or a center"));
    // @impl 0f87-6b22-88ef-7110
    // Wall asks for a width first; without lines selected, it then stays
    // on until Escape.
    addTool(operations, Viewer::Tool::Wall, "wall", tr("Wall"),
            tr("gives the selected lines, or those you click, a width"));
    disconnect(tools_[Viewer::Tool::Wall], &QAction::triggered, this,
               nullptr);
    connect(tools_[Viewer::Tool::Wall], &QAction::triggered, this,
            &MainWindow::startWalls);
    keepOn_.erase(operations->widgetForAction(tools_[Viewer::Tool::Wall]));
    tools_[Viewer::Tool::Wall]->setToolTip(
        tr("Wall...: gives the selected lines, or those you then click, a "
           "width (Escape ends)"));
    tools_[Viewer::Tool::Wall]->setStatusTip(
        tools_[Viewer::Tool::Wall]->toolTip());
    // @impl 0f87-6b23-d30e-854b
    // The same for what goes in a wall.
    const std::tuple<Viewer::Tool, const char *, QString, QString> ins[] = {
        {Viewer::Tool::Opening, "opening", tr("Opening"),
         tr("makes openings in the walls you then click (Escape ends)")},
        {Viewer::Tool::Door, "door", tr("Door"),
         tr("puts doors in the walls you then click, opening on the side "
            "you click; shift hinges them at the other side (Escape "
            "ends)")},
        {Viewer::Tool::Window, "window", tr("Window"),
         tr("puts windows in the walls you then click (Escape ends)")}};
    for (const auto &[tool, key, name, what] : ins) {
        addTool(operations, tool, key, name, what);
        QAction *a = tools_[tool];
        disconnect(a, &QAction::triggered, this, nullptr);
        connect(a, &QAction::triggered, this,
                [this, tool = tool, kind = std::string(key)] {
                    startOpenings(tool, kind);
                });
        keepOn_.erase(operations->widgetForAction(a));
        a->setToolTip(name + "...: " + what);
        a->setStatusTip(a->toolTip());
    }
    QAction *keep = new QAction(tr("Keep Symmetric"), this);
    keep->setObjectName("keepSymmetric");
    keep->setIcon(dpIcon("symmetric", IconStyle::Constraint));
    keep->setCheckable(true);
    keep->setToolTip(tr("Keep Symmetric: what Symmetry makes stays "
                        "symmetric, by a constraint; otherwise it is a "
                        "one-time copy"));
    connect(keep, &QAction::toggled, viewer_, &Viewer::setKeepSymmetric);
    operations->addAction(keep);
    geometry->addAction(keep);
    operations->addSeparator();
    operations->addAction(duplicate_);
    geometry->addAction(duplicate_);

    // @impl 0f87-6b19-b5f8-84b4
    // The constraint and annotation toolbars, and their menus, from the
    // tools the plugins describe.
    for (auto [group, menuName, barName] :
         {std::tuple{"constraint", tr("&Constraints"), tr("Constraints")},
          std::tuple{"annotation", tr("&Annotations"), tr("Annotations")}}) {
        QMenu *menu = menuBar()->addMenu(menuName);
        // Constraints get a row of their own, below the others.
        if (QString(group) == "constraint")
            addToolBarBreak();
        QToolBar *bar = addToolBar(barName);
        bar->setObjectName(QString(group) + "s");
        for (const json &t : core_.tools()) {
            if (t.value("group", "") != group)
                continue;
            QString label = QString::fromStdString(t.value("label", ""));
            QAction *a = new QAction(label, this);
            a->setIcon(dpIcon(QString::fromStdString(t.value("name", "")),
                              QString(group) == "constraint"
                                  ? IconStyle::Constraint
                                  : IconStyle::Annotation));
            a->setCheckable(true);
            a->setToolTip(label + ": " +
                          QString::fromStdString(t.value("description", "")) +
                          tr(" (click once for one, twice to keep it on)"));
            a->setStatusTip(a->toolTip());
            connect(a, &QAction::triggered, this, [this, t] {
                viewer_->setPluginTool(t, false);
                viewer_->setFocus();
            });
            actions->addAction(a);
            bar->addAction(a);
            menu->addAction(a);
            QWidget *button = bar->widgetForAction(a);
            button->installEventFilter(this);
            keepOn_[button] = [this, t] { viewer_->setPluginTool(t, true); };
            keyed_["tool:" + QString::fromStdString(t.value("name", ""))] = a;
        }
        menu->setEnabled(!menu->isEmpty());
    }

    QMenu *help = menuBar()->addMenu(tr("&Help"));
    help->addAction(dpIcon("help", IconStyle::Geometry),
                    tr("&About draftpad"), this, [this] {
        QString socket = core_.socketPath();
        QMessageBox::about(
            this, tr("About draftpad"),
            tr("<b>draftpad</b>, a 2D parametric drafting program.") +
                "<p>" +
                (socket.isEmpty()
                     ? tr("Scripts cannot reach this drawing: no socket.")
                     : tr("Scripts and agents reach this drawing on "
                          "<tt>%1</tt>.")
                           .arg(socket.toHtmlEscaped())));
    });
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::MouseButtonDblClick) {
        auto it = keepOn_.find(watched);
        if (it != keepOn_.end()) {
            it->second();
            viewer_->setFocus();
            return true;
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

// @impl 0f87-6b22-88ef-7110
void MainWindow::startWalls()
{
    // From the wall selected, if one is; else as the last time.
    QSettings q;
    walls::Settings from{q.value("wall/width", "200 mm").toString(),
                         q.value("wall/side", "center").toString()};
    for (const std::string &id : core_.selection())
        if (const Shape *s = core_.shape(id); s && s->isWall()) {
            const json props = s->data.value("props", json::object());
            from = {valueText(props.value("width", json(0))) + " " +
                        core_.unit(),
                    QString::fromStdString(props.value("side", "center"))};
            break;
        }
    const auto chosen = walls::ask(this, from, core_.unit());
    if (!chosen) {
        // The button went down by itself.
        emit viewer_->toolChanged();
        return;
    }
    q.setValue("wall/width", chosen->width);
    q.setValue("wall/side", chosen->side);
    viewer_->setWall(*chosen);
    viewer_->setTool(Viewer::Tool::Wall, viewer_->selectedForWalls().empty());
    viewer_->setFocus();
}

// @impl 0f87-6b23-d30e-854b
void MainWindow::startOpenings(Viewer::Tool tool, const std::string &kind)
{
    // The last width of that kind.
    QSettings q;
    const QString key = "opening/" + QString::fromStdString(kind);
    const QString width = walls::askOpening(
        this, kind,
        q.value(key, kind == "window" ? "1200 mm" : "900 mm").toString(),
        core_.unit());
    if (width.isEmpty()) {
        emit viewer_->toolChanged();
        return;
    }
    q.setValue(key, width);
    viewer_->setOpeningWidth(width);
    viewer_->setTool(tool, true);
    viewer_->setFocus();
}

// @impl 0f87-6b19-b5f8-da85
QMenu *MainWindow::contextMenu(const std::string &id)
{
    auto *menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    const Shape *s = core_.shape(id);
    if (!s)
        return menu;
    core_.setSelection({id});
    menu->addSection(s->label());
    const json props = s->data.value("props", json::object());
    // A dimension is a constraint or an annotation: the same flag.
    if (props.contains("constraint")) {
        QAction *a = menu->addAction(tr("Constraint"));
        a->setObjectName("constraint");
        a->setCheckable(true);
        a->setChecked(props.value("constraint", true));
        connect(a, &QAction::toggled, this, [this, id](bool on) {
            core_.run("feature.set",
                      {{"id", id}, {"props", {{"constraint", on}}}});
        });
    }
    if (s->role == "geometry" && s->kind != Shape::Kind::Other) {
        QAction *a = menu->addAction(tr("Construction"));
        a->setObjectName("construction");
        a->setCheckable(true);
        a->setChecked(s->construction);
        connect(a, &QAction::toggled, this, [this, id](bool on) {
            core_.run("feature.set", {{"id", id}, {"construction", on}});
        });
    }
    // @impl 0f87-6b23-d30e-854b
    // A door turned either way.
    if (s->isOpening() && s->prop("kind") == "door")
        for (const auto &[key, label] :
             {std::pair<const char *, QString>{"hinge", tr("Flip Hinge")},
              {"swing", tr("Flip Swing")}}) {
            const auto both = walls::choices(key);
            const bool first = both[0].first.toStdString() == s->prop(key);
            QAction *a = menu->addAction(label);
            a->setObjectName(QString("flip:") + key);
            connect(a, &QAction::triggered, this,
                    [this, id, k = std::string(key),
                     to = both[first ? 1 : 0].first.toStdString()] {
                        core_.run("feature.set",
                                  {{"id", id}, {"props", {{k, to}}}});
                    });
        }
    menu->addSeparator();
    menu->addAction(zoomSel_);
    if (!Core::isFrame(id))
        menu->addAction(hideShow_);
    if (!Core::isFrame(id))
        menu->addAction(delete_);
    return menu;
}

void MainWindow::refresh()
{
    // The tree, in creation order; anonymous features are not in it.
    syncing_ = true;
    fillTree();
    syncing_ = false;
    tree_->resizeColumnToContents(0);
    refreshSheets();
    refreshLayers();
    syncTreeSelection();
    showParams();
    undo_->setEnabled(core_.canUndo());
    redo_->setEnabled(core_.canRedo());
    QString name = core_.path().isEmpty()
                       ? tr("Untitled")
                       : QFileInfo(core_.path()).fileName();
    setWindowTitle(name + "[*] - draftpad");
    setWindowModified(core_.modified());
    updateStatus();
}

// @impl 0f87-6b19-a995-59a9
void MainWindow::syncTreeSelection()
{
    syncing_ = true;
    tree_->clearSelection();
    for (QTreeWidgetItemIterator it(tree_); *it; ++it) {
        QTreeWidgetItem *item = *it;
        if (core_.selected(
                item->data(0, Qt::UserRole).toString().toStdString())) {
            item->setSelected(true);
            tree_->scrollToItem(item);
        }
    }
    syncing_ = false;
}

// @impl 0f87-6b19-b088-ecd0
void MainWindow::showParams()
{
    if (putOff(params_, &MainWindow::showParams))
        return;
    syncing_ = true;
    params_->setRowCount(0);
    params_->clearSpans();
    styled_ = json::array();
    syncing_ = false;
    auto styleable = [](const Shape &k) {
        return k.role == "geometry" || k.role == "guide";
    };
    // @impl 0f87-6b1c-26e7-7408
    // Several features, all geometry or guides: their graphics.
    if (core_.selection().size() > 1) {
        std::vector<const Shape *> shapes;
        for (const std::string &id : core_.selection())
            if (const Shape *k = core_.shape(id);
                k && !Core::isFrame(id) && styleable(*k))
                shapes.push_back(k);
        if (shapes.size() == core_.selection().size()) {
            syncing_ = true;
            addSection(*params_, tr("%n features", nullptr,
                                    int(shapes.size())));
            graphicsRows(shapes);
            syncing_ = false;
        }
        return;
    }
    // The fields of the one selected feature.
    if (core_.selection().size() != 1)
        return;
    const Shape *s = core_.shape(core_.selection().front());
    if (!s)
        return;
    syncing_ = true;
    // A row: its label, its value, and what editing it changes: "name",
    // "param:<name>", or nothing (read-only).
    const bool anonymous = s->anonymous;
    auto row = [this, anonymous](const QString &k, const QString &v,
                                 const QString &edits = QString()) {
        int r = params_->rowCount();
        params_->insertRow(r);
        auto *key = new QTableWidgetItem(k);
        key->setFlags(key->flags() & ~Qt::ItemIsEditable);
        auto *value = new QTableWidgetItem(v);
        value->setData(Qt::UserRole, edits);
        value->setData(Qt::UserRole + 1, v);
        if (edits.isEmpty()) {
            value->setFlags(value->flags() & ~Qt::ItemIsEditable);
            value->setForeground(Qt::darkGray);
        }
        // @impl 0f87-6b1a-4b77-d8f3
        // An anonymous point's fields are grayed: editing one makes it
        // a real point.
        if (anonymous) {
            key->setForeground(Qt::gray);
            value->setForeground(Qt::gray);
            value->setToolTip(tr("An anonymous point: changing it makes "
                                 "it a named point"));
        }
        params_->setItem(r, 0, key);
        params_->setItem(r, 1, value);
    };
    const json &f = s->data;
    if (!s->anonymous) // the frame's names are fixed
        row(tr("name"), s->name, Core::isFrame(s->id) ? "" : "name");
    row(tr("type"), s->type);
    if (Core::isFrame(s->id)) {
        syncing_ = false;
        return;
    }
    // @impl 0f87-6b19-fa5e-d130
    // The layer, among those of its tab: a drop-down.
    if (const TabInfo *t = core_.tabOfLayer(s->layer)) {
        row(tr("layer"), QString());
        auto *box = new QComboBox;
        box->setObjectName("layerBox");
        box->setFrame(false);
        for (const LayerInfo &l : t->layers) {
            box->addItem(displayName(l.name), QString::fromStdString(l.id));
            if (l.id == s->layer)
                box->setCurrentIndex(box->count() - 1);
        }
        std::string id = s->id;
        connect(box, &QComboBox::activated, this, [this, box, id](int i) {
            std::string layer = box->itemData(i).toString().toStdString();
            const Shape *now = core_.shape(id);
            if (now && now->layer != layer)
                core_.run("feature.set", {{"id", id}, {"layer", layer}});
        });
        params_->setCellWidget(params_->rowCount() - 1, 1, box);
    }
    // @impl 0f87-6b1a-50e3-7276
    // Its inputs: a double click lets the user click another one.
    const json refs = f.value("refs", json::array());
    for (std::size_t i = 0; i < refs.size(); ++i) {
        const json &r = refs[i];
        const Shape *in = r.is_string() ? core_.shape(r) : nullptr;
        QString text = in ? (in->anonymous ? tr("point at %1, %2")
                                                 .arg(in->a.x())
                                                 .arg(in->a.y())
                                           : in->label())
                          : valueText(r);
        row(tr("input %1").arg(i + 1), text, "ref:" + QString::number(i));
        QTableWidgetItem *v = params_->item(params_->rowCount() - 1, 1);
        v->setFlags(v->flags() & ~Qt::ItemIsEditable);
        v->setToolTip(tr("Double-click, then click its new input in the "
                         "view"));
    }
    const json &names = f.value("paramNames", json::array());
    const json &values = f.value("params", json::array());
    for (std::size_t i = 0; i < values.size(); ++i) {
        QString n = i < names.size() ? valueText(names[i])
                                     : QString::number(i);
        row(n, valueText(values[i]), "param:" + n);
    }
    // Copies: items() of a temporary would outlive it.
    const json props = f.value("props", json::object());
    const json vertices = f.value("vertices", json::object());
    // @impl 0f87-6b19-b5f8-da85
    // The constraint flag is a check box; a value and a text are typed.
    for (const auto &[k, v] : props.items()) {
        QString key = QString::fromStdString(k);
        if (k == "constraint" && v.is_boolean()) {
            row(key, QString(), "flag:constraint");
            QTableWidgetItem *box = params_->item(params_->rowCount() - 1, 1);
            box->setFlags((box->flags() | Qt::ItemIsUserCheckable) &
                          ~Qt::ItemIsEditable);
            box->setForeground(QPalette().text());
            box->setCheckState(v.get<bool>() ? Qt::Checked : Qt::Unchecked);
        } else if (k == "value" && s->role == "annotation" &&
                   f.contains("measure")) {
            // @impl 0f87-6b21-2140-d6f3
            // What it measures, below: not a value to edit.
        } else if (s->isOpening() && !walls::choices(k).empty()) {
            // @impl 0f87-6b23-d30e-854b
            // A door's hinge and swing are nothing to the others.
            if ((k == "hinge" || k == "swing") && s->prop("kind") != "door")
                continue;
            row(k == "from" ? tr("position from") : key, QString());
            auto *box = new QComboBox;
            box->setObjectName(key + "Box");
            box->setFrame(false);
            for (const auto &[value, label] : walls::choices(k))
                box->addItem(label, value);
            box->setCurrentIndex(box->findData(valueText(v)));
            connect(box, &QComboBox::activated, this,
                    [this, box, k, id = s->id](int i) {
                        setOpening(id, k,
                                   box->itemData(i).toString().toStdString());
                    });
            params_->setCellWidget(params_->rowCount() - 1, 1, box);
        } else if (k == "side" && s->isWall()) {
            // @impl 0f87-6b22-88ef-7110
            // A wall's side of its line: a drop-down.
            row(tr("position"), QString());
            auto *box = new QComboBox;
            box->setObjectName("sideBox");
            box->setFrame(false);
            for (const auto &[side, label] : walls::sides())
                box->addItem(label, side);
            box->setCurrentIndex(box->findData(valueText(v)));
            connect(box, &QComboBox::activated, this,
                    [this, box, id = s->id](int i) {
                        core_.run(
                            "feature.set",
                            {{"id", id},
                             {"props",
                              {{"side", box->itemData(i)
                                            .toString()
                                            .toStdString()}}}});
                    });
            params_->setCellWidget(params_->rowCount() - 1, 1, box);
        } else if (k == "value" || k == "text" || k == "width") {
            row(key, valueText(v), "prop:" + key);
        } else {
            row(key, valueText(v));
        }
    }
    // What a feature is built on shows through its vertices.
    std::vector<std::string> order = {"start", "end", "center"};
    for (const auto &[k, v] : vertices.items())
        if (std::find(order.begin(), order.end(), k) == order.end() &&
            k != "middle")
            order.push_back(k);
    for (const std::string &k : order)
        if (vertices.contains(k))
            row(QString::fromStdString(k), valueText(vertices[k][0]) +
                                               ", " +
                                               valueText(vertices[k][1]));
    if (!s->problem.isEmpty()) {
        row(tr("problem"), s->problem);
        params_->item(params_->rowCount() - 1, 1)
            ->setForeground(palette::over);
    }
    if (f.contains("measure"))
        row(tr("measure"), valueText(f["measure"]));
    if (f.contains("state"))
        row(tr("state"), valueText(f["state"]));
    if (styleable(*s))
        graphicsRows({s});
    attributeRows(*s);
    syncing_ = false;
}

// @impl 0f87-6b23-d30e-854b
void MainWindow::setOpening(const std::string &id, const std::string &key,
                            const std::string &value)
{
    const Shape *s = core_.shape(id);
    if (!s || s->prop(key.c_str()) == value)
        return;
    json p = {{"id", id}, {"props", {{key, value}}}};
    // Measured from the other end, it stays where it is.
    if (key == "from")
        if (const Shape *wall = core_.shape(s->owner))
            if (const Shape *line = core_.shape(
                    wall->data["refs"][0].get<std::string>()))
                p["params"] = {std::hypot(line->b.x() - line->a.x(),
                                          line->b.y() - line->a.y()) -
                               s->data["params"][0].get<double>() -
                               s->data["props"]["width"].get<double>()};
    core_.run("feature.set", p);
}

// @impl 0f87-6b1c-26e7-7408
void MainWindow::graphicsRows(const std::vector<const Shape *> &shapes)
{
    for (const Shape *s : shapes)
        styled_.push_back(s->id);
    // A setting the features share; nothing when they differ, null when
    // none has it.
    auto common = [&shapes](const char *key) -> std::optional<json> {
        json first = shapes.front()->data.value("style", json::object())
                         .value(key, json());
        for (const Shape *s : shapes)
            if (s->data.value("style", json::object()).value(key, json()) !=
                first)
                return std::nullopt;
        return first;
    };
    const json ids = styled_;
    auto set = [this, ids](const char *key, json value) {
        core_.run("feature.style",
                  {{"ids", ids}, {"style", {{key, std::move(value)}}}});
    };
    bool points = false, lines = false;
    for (const Shape *s : shapes)
        (s->kind == Shape::Kind::Point ? points : lines) = true;
    addSection(*params_, tr("Graphics"));

    // The color: a swatch; a click picks another, its menu resets it.
    addRow(*params_, tr("color"));
    auto *color = new QToolButton;
    color->setObjectName("colorButton");
    color->setAutoRaise(true);
    color->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    std::optional<json> c = common("color");
    QColor shown = c && c->is_string()
                       ? QColor(QString::fromStdString(c->get<std::string>()))
                       : Styles::current()
                             .of(Medium::Screen, entityOf(*shapes.front()))
                             .color;
    QPixmap swatch(14, 14);
    swatch.fill(shown);
    {
        QPainter p(&swatch);
        p.setPen(palette::disabled);
        p.drawRect(0, 0, 13, 13);
    }
    color->setIcon(QIcon(swatch));
    color->setText(!c                ? tr("mixed")
                   : c->is_string() ? shown.name()
                                    : tr("default"));
    color->setPopupMode(QToolButton::MenuButtonPopup);
    auto *menu = new QMenu(color);
    menu->addAction(tr("Default"), this, [set] { set("color", nullptr); });
    color->setMenu(menu);
    connect(color, &QToolButton::clicked, this, [this, set, shown] {
        QColor picked = QColorDialog::getColor(shown, this, tr("Color"));
        if (picked.isValid())
            set("color", picked.name().toStdString());
    });
    params_->setCellWidget(params_->rowCount() - 1, 1, color);

    // A list of patterns or symbols, each drawn.
    auto list = [&](const char *key, const QString &label, bool point,
                    const std::vector<std::pair<const char *, const char *>>
                        &choices) {
        addRow(*params_, label);
        auto *box = new QComboBox;
        box->setObjectName(QString(key) + "Box");
        box->setFrame(false);
        std::optional<json> now = common(key);
        for (const auto &[value, name] : choices) {
            box->addItem(graphics::choiceIcon(point, value), tr(name),
                         QString(value));
            const std::string cur =
                now && now->is_string() ? now->get<std::string>() : "";
            if (now && cur == value)
                box->setCurrentIndex(box->count() - 1);
        }
        if (!now)
            box->setCurrentIndex(-1); // they differ
        std::string k = key;
        connect(box, &QComboBox::activated, this,
                [this, box, set, k](int i) {
                    QString v = box->itemData(i).toString();
                    // @impl 0f87-6b1c-3f2d-be22
                    if (k == "point" && v == "svg") {
                        chooseMarker();
                        return;
                    }
                    set(k.c_str(),
                        v.isEmpty() ? json() : json(v.toStdString()));
                });
        params_->setCellWidget(params_->rowCount() - 1, 1, box);
    };
    // A number typed; cleared, the default.
    auto number = [&](const char *key, const QString &label) {
        std::optional<json> now = common(key);
        QString text = !now               ? QString()
                       : now->is_number() ? valueText(*now)
                                          : tr("default");
        addRow(*params_, label, text, QString("style:") + key);
    };
    if (lines)
        list("line", tr("line"), false, graphics::lineChoices());
    number("width", tr("width"));
    if (points) {
        list("point", tr("point"), true, graphics::pointChoices());
        // @impl 0f87-6b1c-3f2d-be22
        // A symbol's button: its picture and title; a click changes it.
        auto symbolButton = [this](const char *name,
                                   const std::optional<json> &key) {
            auto *b = new QToolButton;
            b->setObjectName(name);
            b->setAutoRaise(true);
            b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
            const SymbolArt *art =
                key && key->is_string() ? symbolArt(core_, *key) : nullptr;
            if (art) {
                b->setIcon(symbolIcon(*art, 16));
                b->setText(art->title.isEmpty()
                               ? QString::fromStdString(*key)
                               : art->title);
                b->setToolTip(QString::fromStdString(*key));
            } else {
                b->setText(key ? tr("choose...") : tr("mixed"));
            }
            params_->setCellWidget(params_->rowCount() - 1, 1, b);
            return b;
        };
        if (std::optional<json> point = common("point");
            point && *point == "svg") {
            addRow(*params_, tr("marker"));
            connect(symbolButton("markerButton", common("marker")),
                    &QToolButton::clicked, this, &MainWindow::chooseMarker);
        }
        number("size", tr("size"));
        // The marker annotation: a check box; checked, its settings.
        std::optional<json> an = common("annotation");
        QTableWidgetItem *on =
            addRow(*params_, tr("annotation"), QString(), "annot:on");
        on->setFlags((on->flags() | Qt::ItemIsUserCheckable) &
                     ~Qt::ItemIsEditable);
        on->setCheckState(!an                 ? Qt::PartiallyChecked
                          : an->is_object() ? Qt::Checked
                                            : Qt::Unchecked);
        on->setToolTip(tr("A symbol drawn next to the point"));
        if (an && an->is_object()) {
            addRow(*params_, tr("symbol"));
            connect(symbolButton("annotationButton",
                                 json(an->value("symbol", ""))),
                    &QToolButton::clicked, this,
                    [this] { chooseAnnotation(false); });
            const json offset = an->value("offset", json::array({0, 0}));
            addRow(*params_, tr("offset x"), valueText(offset[0]),
                   "annot:x");
            addRow(*params_, tr("offset y"), valueText(offset[1]),
                   "annot:y");
            addRow(*params_, tr("in"));
            auto *unit = new QComboBox;
            unit->setObjectName("annotationUnitBox");
            unit->setFrame(false);
            unit->addItem(tr("pixels"), "px");
            unit->addItem(tr("drawing units (%1)").arg(core_.unit()),
                          "drawing");
            unit->setCurrentIndex(an->value("unit", "px") == "drawing");
            connect(unit, &QComboBox::activated, this, [this, unit](int i) {
                json a = currentAnnotation();
                a["unit"] = unit->itemData(i).toString().toStdString();
                setAnnotation(a);
            });
            params_->setCellWidget(params_->rowCount() - 1, 1, unit);
            addRow(*params_, tr("symbol size"),
                   valueText(an->value("size", 24.0)), "annot:size");
            QTableWidgetItem *leader =
                addRow(*params_, tr("leader"), QString(), "annot:leader");
            leader->setFlags((leader->flags() | Qt::ItemIsUserCheckable) &
                             ~Qt::ItemIsEditable);
            leader->setCheckState(an->value("leader", false) ? Qt::Checked
                                                             : Qt::Unchecked);
        }
    }
}

// @impl 0f87-6b1c-3f2d-be22
json MainWindow::currentAnnotation() const
{
    if (styled_.empty())
        return json::object();
    const Shape *s = core_.shape(styled_[0]);
    json a = s ? s->data.value("style", json::object())
                     .value("annotation", json::object())
               : json::object();
    return a.is_object() ? a : json::object();
}

void MainWindow::setAnnotation(const json &annotation)
{
    if (!core_.run("feature.style",
                   {{"ids", styled_},
                    {"style", {{"annotation", annotation}}}}))
        showParams();
}

void MainWindow::chooseMarker()
{
    const json ids = styled_;
    const Shape *s = ids.empty() ? nullptr : core_.shape(ids[0]);
    const std::string now = s ? s->graphics.marker : std::string();
    std::optional<std::string> key =
        chooseSymbol(this, core_, now, symbolChooserShown);
    if (!key || !core_.run("feature.style",
                           {{"ids", ids},
                            {"style", {{"point", "svg"}, {"marker", *key}}}}))
        showParams(); // as it was
}

void MainWindow::chooseAnnotation(bool fresh)
{
    json a = fresh ? json{{"offset", {16, 16}},
                          {"unit", "px"},
                          {"size", 24},
                          {"leader", false}}
                   : currentAnnotation();
    std::optional<std::string> key = chooseSymbol(
        this, core_, a.value("symbol", ""), symbolChooserShown);
    if (!key) {
        showParams();
        return;
    }
    a["symbol"] = *key;
    setAnnotation(a);
}

// @impl 0f87-6b1c-26e7-0de1
QString MainWindow::attributeText(const json &a) const
{
    const std::string type = a.value("type", "");
    const json &v = a.contains("value") ? a["value"] : json();
    if (type == "boolean")
        return v.is_boolean() && v.get<bool>() ? tr("yes") : tr("no");
    if (v.is_string())
        return QString::fromStdString(v.get<std::string>());
    if (v.is_number_integer())
        return QString::number(v.get<std::int64_t>());
    if (!v.is_number())
        return QString::fromStdString(v.dump());
    QString n = QString::number(v.get<double>(), 'g', 10);
    if (type == "length")
        return n + " " + core_.unit();
    if (type == "angle")
        return n + QChar(0x00b0);
    return n;
}

// @impl 0f87-6b1c-26e7-0de1
void MainWindow::attributeRows(const Shape &s)
{
    if (Core::isFrame(s.id))
        return;
    // The title, with buttons to add one and remove the current one.
    addSection(*params_, tr("Attributes"), false);
    auto *buttons = new QWidget;
    auto *layout = new QHBoxLayout(buttons);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(2);
    auto *add = new QToolButton;
    add->setObjectName("addAttribute");
    add->setText(tr("Add..."));
    add->setToolTip(tr("Adds an attribute of your own to %1")
                        .arg(s.label()));
    add->setAutoRaise(true);
    connect(add, &QToolButton::clicked, this, &MainWindow::addAttribute);
    auto *remove = new QToolButton;
    remove->setObjectName("removeAttribute");
    remove->setText(tr("Remove"));
    remove->setToolTip(tr("Removes the attribute of the current row"));
    remove->setAutoRaise(true);
    remove->setEnabled(false);
    const std::string id = s.id;
    connect(remove, &QToolButton::clicked, this, [this, id] {
        QString name = currentAttribute();
        if (!name.isEmpty())
            core_.run("attribute.delete",
                      {{"id", id}, {"name", name.toStdString()}});
    });
    layout->addWidget(add);
    layout->addWidget(remove);
    layout->addStretch();
    params_->setCellWidget(params_->rowCount() - 1, 1, buttons);
    // Each one: its name and its value edited in place; a yes/no a
    // check box.
    for (const json &a : s.data.value("attributes", json::array())) {
        const QString name = QString::fromStdString(a.value("name", ""));
        const std::string type = a.value("type", "");
        QTableWidgetItem *value =
            addRow(*params_, name,
                   type == "boolean" ? QString() : attributeText(a),
                   (type == "boolean" ? "attrbool:" : "attr:") + name);
        QTableWidgetItem *key = params_->item(value->row(), 0);
        key->setFlags(key->flags() | Qt::ItemIsEditable);
        key->setData(Qt::UserRole, "attrname:" + name);
        key->setData(Qt::UserRole + 1, name);
        const QString tip =
            tr("%1, of type %2; right-click to delete it or change its "
               "type")
                .arg(name, typeName(type));
        key->setToolTip(tip);
        value->setToolTip(tip);
        if (type == "boolean") {
            value->setFlags((value->flags() | Qt::ItemIsUserCheckable) &
                            ~Qt::ItemIsEditable);
            value->setCheckState(a.value("value", false) ? Qt::Checked
                                                         : Qt::Unchecked);
        }
    }
}

QString MainWindow::currentAttribute() const
{
    QTableWidgetItem *key = params_->item(params_->currentRow(), 0);
    QString edits = key ? key->data(Qt::UserRole).toString() : QString();
    return edits.startsWith("attrname:") ? edits.mid(9) : QString();
}

// @impl 0f87-6b1c-26e7-0de1
void MainWindow::addAttribute()
{
    if (core_.selection().size() != 1)
        return;
    const std::string id = core_.selection().front();
    const Shape *s = core_.shape(id);
    if (!s)
        return;
    QDialog dialog(this);
    dialog.setObjectName("attributeDialog");
    dialog.setWindowTitle(tr("New attribute of %1").arg(s->label()));
    auto *form = new QFormLayout(&dialog);
    // A name not taken yet.
    std::set<std::string> taken;
    for (const json &a : s->data.value("attributes", json::array()))
        taken.insert(a.value("name", ""));
    int n = 1;
    while (taken.count("attribute" + std::to_string(n)))
        ++n;
    auto *name = new QLineEdit(QString("attribute%1").arg(n));
    name->setObjectName("attributeName");
    auto *type = new QComboBox;
    type->setObjectName("attributeType");
    for (const auto &[t, label] : kTypes)
        type->addItem(tr(label), QString(t));
    type->setCurrentIndex(5); // text
    auto *value = new QLineEdit;
    value->setObjectName("attributeValue");
    auto hint = [this, type, value] {
        const QString t = type->currentData().toString();
        value->setPlaceholderText(
            t == "integer"   ? "12"
            : t == "real"    ? "0.25"
            : t == "length"  ? "10 " + core_.unit()
            : t == "angle"   ? QString("30") + QChar(0x00b0)
            : t == "boolean" ? tr("yes or no")
                             : QString());
    };
    hint();
    connect(type, &QComboBox::currentIndexChanged, &dialog, hint);
    auto *error = new QLabel;
    error->setObjectName("attributeError");
    error->setStyleSheet("color: #c03020");
    error->setWordWrap(true);
    form->addRow(tr("Name"), name);
    form->addRow(tr("Type"), type);
    form->addRow(tr("Value"), value);
    form->addRow(error);
    auto *box =
        new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(box);
    connect(box, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    // Added, or the dialog stays and says why not.
    connect(&core_, &Core::failed, &dialog, [error](const QString &m) {
        error->setText(m);
    });
    connect(box, &QDialogButtonBox::accepted, &dialog, [&] {
        std::string n = name->text().trimmed().toStdString();
        if (taken.count(n)) {
            error->setText(tr("%1 already has an attribute %2")
                               .arg(s->label(), name->text().trimmed()));
            return;
        }
        json p = {{"id", id},
                  {"name", n},
                  {"type", type->currentData().toString().toStdString()}};
        if (!value->text().trimmed().isEmpty())
            p["value"] = value->text().trimmed().toStdString();
        if (core_.run("attribute.set", p))
            dialog.accept();
    });
    if (attributeDialogShown)
        attributeDialogShown(dialog);
    dialog.exec();
}

// @impl 0f87-6b1a-50e3-7276
void MainWindow::replaceInput(int index)
{
    if (core_.selection().size() != 1)
        return;
    std::string id = core_.selection().front();
    const Shape *s = core_.shape(id);
    if (!s || !s->data.contains("refs") ||
        index >= int(s->data["refs"].size()))
        return;
    const json old = s->data["refs"][std::size_t(index)];
    const Shape *was = old.is_string() ? core_.shape(old) : nullptr;
    auto kindOf = [](const Shape *k) {
        if (!k)
            return Shape::Kind::Point; // a place
        return k->kind == Shape::Kind::Arc ? Shape::Kind::Circle : k->kind;
    };
    Shape::Kind kind = kindOf(was);
    if (old.is_object() && old.contains("frame")) // the origin, an axis
        kind = old["frame"] == "origin" ? Shape::Kind::Point
                                        : Shape::Kind::Line;
    QString what = kind == Shape::Kind::Point  ? tr("a point, or a place")
                   : kind == Shape::Kind::Line ? tr("a line")
                                               : tr("a circle or an arc");
    prompt_->setText(tr("Click its new input: %1; Escape cancels").arg(what));
    replacing_ = true;
    viewer_->picker = [this, id, index, kind, kindOf,
                       what](const Viewer::Pick &k) {
        json input;
        if (kind == Shape::Kind::Point)
            input = k.point;
        else if (const Shape *s = core_.shape(k.feature);
                 s && kindOf(s) == kind && s->id != id)
            input = Core::refOf(s->id);
        if (input.is_null()) {
            feedback_->setText(tr("Click %1").arg(what));
            return;
        }
        // Clearing the picker destroys this lambda: copies first.
        MainWindow *self = this;
        const std::string feature = id;
        const std::size_t at = std::size_t(index);
        self->replacing_ = false;
        self->viewer_->picker = nullptr;
        self->prompt_->clear();
        const Shape *now = self->core_.shape(feature);
        if (!now)
            return;
        json refs = now->data.value("refs", json::array());
        refs[at] = input;
        self->core_.run("feature.set", {{"id", feature}, {"refs", refs}});
        self->showParams();
    };
}

namespace {

// @impl 0f87-6b22-48d1-3d48
/// Edits cells as usual, noting which view an editor is applying to.
class WatchedDelegate : public QStyledItemDelegate {
public:
    WatchedDelegate(QAbstractItemView *view, QAbstractItemView *&editing)
        : QStyledItemDelegate(view), view_(view), editing_(editing)
    {
    }
    void setModelData(QWidget *editor, QAbstractItemModel *model,
                      const QModelIndex &index) const override
    {
        QAbstractItemView *before = std::exchange(editing_, view_);
        QStyledItemDelegate::setModelData(editor, model, index);
        editing_ = before;
    }

private:
    QAbstractItemView *view_;
    QAbstractItemView *&editing_; ///< the window's, which outlives this
};

} // namespace

void MainWindow::watchEdits(QAbstractItemView *view)
{
    view->setItemDelegate(new WatchedDelegate(view, editing_));
}

// @impl 0f87-6b22-48d1-3d48
bool MainWindow::putOff(QAbstractItemView *view,
                        void (MainWindow::*rebuild)())
{
    if (!view || editing_ != view)
        return false;
    QMetaObject::invokeMethod(this, rebuild, Qt::QueuedConnection);
    return true;
}

void MainWindow::paramEdited(QTableWidgetItem *item)
{
    if (syncing_)
        return;
    QString edits = item->data(Qt::UserRole).toString();
    QString text = item->text().trimmed();
    const QString before = item->data(Qt::UserRole + 1).toString();
    json p = {{"id", core_.selection().front()}};
    // @impl 0f87-6b1c-26e7-0de1
    // An attribute renamed, set, checked; as typed, read by the core.
    if (edits.startsWith("attrname:")) {
        if (text != before &&
            (text.isEmpty() ||
             !core_.run("attribute.rename",
                        {{"id", p["id"]},
                         {"name", before.toStdString()},
                         {"to", text.toStdString()}})))
            showParams();
        return;
    }
    if (item->column() != 1)
        return;
    if (edits.startsWith("attrbool:")) {
        core_.run("attribute.set",
                  {{"id", p["id"]},
                   {"name", edits.mid(9).toStdString()},
                   {"value", item->checkState() == Qt::Checked}});
        return;
    }
    if (edits.startsWith("attr:")) {
        if (text != before &&
            !core_.run("attribute.set",
                       {{"id", p["id"]},
                        {"name", edits.mid(5).toStdString()},
                        {"value", text.toStdString()}}))
            showParams();
        return;
    }
    // @impl 0f87-6b1c-3f2d-be22
    // The marker annotation: on or off, its leader, its numbers.
    if (edits.startsWith("annot:")) {
        const QString what = edits.mid(6);
        const bool checked = item->checkState() == Qt::Checked;
        if (what == "on") {
            if (checked)
                chooseAnnotation(true);
            else
                setAnnotation(nullptr);
            return;
        }
        json a = currentAnnotation();
        if (what == "leader") {
            a["leader"] = checked;
            setAnnotation(a);
            return;
        }
        if (text == before)
            return;
        bool number = false;
        double v = text.toDouble(&number);
        if (!number) {
            showParams();
            return;
        }
        if (what == "size") {
            a["size"] = v;
        } else {
            json offset = a.value("offset", json::array({0, 0}));
            offset[what == "x" ? 0 : 1] = v;
            a["offset"] = offset;
        }
        setAnnotation(a);
        return;
    }
    // @impl 0f87-6b1c-26e7-7408
    // A width or a size; cleared, the default.
    if (edits.startsWith("style:")) {
        if (text == before)
            return;
        bool number = false;
        double v = text.toDouble(&number);
        json value = text.isEmpty() || text == tr("default") ? json()
                     : number                                ? json(v)
                                                 : json(text.toStdString());
        if (!core_.run("feature.style",
                       {{"ids", styled_},
                        {"style", {{edits.mid(6).toStdString(), value}}}}))
            showParams();
        return;
    }
    if (edits == "flag:constraint") {
        p["props"] = {{"constraint", item->checkState() == Qt::Checked}};
        if (!core_.run("feature.set", p))
            showParams();
        return;
    }
    if (edits.isEmpty() || text == item->data(Qt::UserRole + 1).toString())
        return;
    if (edits.startsWith("prop:")) {
        // A value as typed ("12", "1.5 cm"); a text as is.
        bool number = false;
        double v = text.toDouble(&number);
        std::string key = edits.mid(5).toStdString();
        p["props"] = {{key, number && (key == "value" || key == "width")
                                ? json(v)
                                : json(text.toStdString())}};
        // @impl 0f87-6b21-2140-d6f3
        // A value that cannot hold would stop every later change.
        p["strict"] = true;
    } else if (edits == "name") {
        p["name"] = text.toStdString();
    } else {
        // As typed: the core reads "12", "1.5 cm" or "30 deg".
        bool number = false;
        double v = text.toDouble(&number);
        json value = number ? json(v) : json(text.toStdString());
        p["params"] = {{edits.mid(6).toStdString(), value}};
    }
    if (!core_.run("feature.set", p))
        showParams(); // back to what it is
}

// @impl 0f87-6b19-b088-ecd0
void MainWindow::deleteSelection()
{
    json ids = json::array();
    for (const std::string &id : core_.selectedFeatures())
        ids.push_back(id);
    if (!ids.empty())
        runDeletion("feature.delete", {{"ids", ids}},
                    [this] { core_.setSelection({}); });
}

// @impl 0f87-6b1a-4b77-c275
// Cancel, change the inputs of what depends on it, or delete that too.
void MainWindow::runDeletion(const std::string &command, json p,
                             std::function<void()> done)
{
    if (core_.run(command, p)) {
        if (done)
            done();
        return;
    }
    if (core_.lastErrorCode() != "has-dependents")
        return;
    json conflicts = core_.lastErrorData();
    feedback_->clear();
    DeletionChoice choice = DeletionChoice::Cancel;
    if (askDeletion) {
        choice = askDeletion(conflicts);
    } else {
        std::set<std::string> ids;
        for (const json &c : conflicts)
            ids.insert(c.value("id", ""));
        QMessageBox box(QMessageBox::Question, tr("Delete"),
                        tr("%n other feature(s) depend on what is "
                           "deleted.",
                           "", int(ids.size())),
                        QMessageBox::Cancel, this);
        box.setInformativeText(tr("Give them new inputs one by one, or "
                                  "delete them too?"));
        QPushButton *reassign =
            box.addButton(tr("Change Their Inputs..."),
                          QMessageBox::AcceptRole);
        QPushButton *cascade =
            box.addButton(tr("Delete Them Too"), QMessageBox::DestructiveRole);
        box.setDefaultButton(reassign);
        box.exec();
        choice = box.clickedButton() == reassign  ? DeletionChoice::Reassign
                 : box.clickedButton() == cascade ? DeletionChoice::Cascade
                                                  : DeletionChoice::Cancel;
    }
    if (choice == DeletionChoice::Cascade) {
        p["cascade"] = true;
        if (core_.run(command, p) && done)
            done();
    } else if (choice == DeletionChoice::Reassign) {
        auto *panel =
            new DeletionPanel(core_, *viewer_, command, p, conflicts, this);
        connect(panel, &DeletionPanel::deleted, this, [done] {
            if (done)
                done();
        });
        panel->show();
    }
}

// @impl 0f87-6b1a-933d-d70d
// The renderer the settings ask for; the CPU's when OpenGL is not there.
void MainWindow::applyRenderer()
{
    const bool gpu = ViewSettings::current().gpu;
    Viewer::Renderer got = viewer_->setRenderer(
        gpu ? Viewer::Renderer::Gpu : Viewer::Renderer::Cpu);
    if (gpu && got != Viewer::Renderer::Gpu)
        feedback_->setText(tr("No OpenGL here: the view is drawn by "
                              "the CPU"));
}

void MainWindow::fillScales()
{
    QMenu *menu = scale_->menu();
    menu->clear();
    for (const ScaleChoice &c : scalesFor(core_.unit())) {
        QAction *a = menu->addAction(c.label);
        a->setCheckable(true);
        a->setChecked(std::abs(viewer_->scaleRatio() / c.ratio - 1) < 1e-3);
        double ratio = c.ratio;
        connect(a, &QAction::triggered, this,
                [this, ratio] { viewer_->setScaleRatio(ratio); });
    }
}

void MainWindow::setUnit(const QString &unit)
{
    if (unit != core_.unit())
        core_.run("document.setUnit", {{"unit", unit.toStdString()}});
}

// The menu goes up from the status bar: the system first, metric (SI)
// or imperial, then the length units of that system. Choosing the
// other system takes its usual unit, mm or in.
void MainWindow::fillUnits()
{
    QMenu *menu = units_->menu();
    menu->clear();
    const bool imperial = isImperial(core_.unit());
    menu->addSection(tr("Unit system"));
    auto *systems = new QActionGroup(menu);
    auto system = [&](const QString &label, bool on, const QString &unit) {
        QAction *a = menu->addAction(label);
        a->setCheckable(true);
        a->setChecked(on);
        systems->addAction(a);
        connect(a, &QAction::triggered, this, [this, on, unit] {
            if (!on)
                setUnit(unit);
        });
    };
    system(tr("Metric (SI)"), !imperial, "mm");
    system(tr("Imperial"), imperial, "in");
    menu->addSection(tr("Length unit"));
    auto *units = new QActionGroup(menu);
    for (const QString &u : imperial ? imperialUnits() : metricUnits()) {
        QAction *a = menu->addAction(u);
        a->setCheckable(true);
        a->setChecked(u == core_.unit());
        units->addAction(a);
        connect(a, &QAction::triggered, this, [this, u] { setUnit(u); });
    }
}

void MainWindow::updateStatus()
{
    units_->setText(tr("%1 · %2")
                        .arg(isImperial(core_.unit())
                                 ? tr("Imperial")
                                 : tr("SI"),
                             core_.unit()));
    scale_->setText(tr("Scale %1").arg(viewer_->scaleText()));
    undoView_->setEnabled(viewer_->canUndoView());
    redoView_->setEnabled(viewer_->canRedoView());
}

bool MainWindow::openFile(const QString &path)
{
    if (!letGo())
        return false;
    if (!core_.run("document.open", {{"path", path.toStdString()}}))
        return false;
    viewer_->reframe();
    addRecentFile(path);
    return true;
}

bool MainWindow::saveFile(const QString &path)
{
    if (path.isEmpty() && core_.path().isEmpty()) {
        QString chosen = QFileDialog::getSaveFileName(
            this, tr("Save the drawing as"), QString(),
            tr("Drawings (*.json)"));
        return !chosen.isEmpty() && saveFile(chosen);
    }
    json p = json::object();
    if (!path.isEmpty())
        p["path"] = path.toStdString();
    if (!core_.run("document.save", p))
        return false;
    addRecentFile(core_.path());
    feedback_->setText(tr("Saved %1").arg(core_.path()));
    return true;
}

bool MainWindow::letGo()
{
    if (!core_.modified())
        return true;
    auto answer = QMessageBox::question(
        this, tr("Unsaved changes"),
        tr("The drawing has changes that are not saved. Save them?"),
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
    if (answer == QMessageBox::Save)
        return saveFile();
    return answer == QMessageBox::Discard;
}

void MainWindow::closeEvent(QCloseEvent *e)
{
    if (letGo())
        e->accept();
    else
        e->ignore();
}
