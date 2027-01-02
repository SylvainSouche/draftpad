// The main window: its panes and status bar, what connects them, the
// files it opens and saves, and what it asks before losing something.
#include "MainWindow.h"
#include "DeletionPanel.h"
#include "Icons.h"
#include "Palette.h"
#include "Settings.h"
#include "SymbolChooser.h"

#include <dp/Units.h>

#include <QAction>
#include <QEvent>
#include <QCloseEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QSplitter>
#include <QStatusBar>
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
    port_ = new ViewPort(this);
    tools_ = new ToolController(core_, *port_, this);
    viewer_ = new Viewer(core_, *port_, *tools_, this);
    tools_->askText = [this]() -> std::optional<QString> {
        return QInputDialog::getText(this, tr("Text"), tr("Text:"));
    };
    buildPanes();
    buildStatusBar();
    buildMenus();
    applyRenderer();
    connectTools();
    connectTree();

    connect(&core_, &Core::changed, this, &MainWindow::refresh);
    connect(&core_, &Core::failed, feedback_, &QLabel::setText);
    connect(&core_, &Core::selectionChanged, this, [this] {
        syncTreeSelection();
        const bool any = !core_.selectedFeatures().empty();
        for (QAction *a : {cut_, copy_, delete_, duplicate_, hideShow_})
            a->setEnabled(any);
        zoomSel_->setEnabled(!core_.selection().empty());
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

// @impl 0f87-6b19-a995-59a9
void MainWindow::buildPanes()
{
    // The left pane: the feature tree and the Layers pane, as tabs, the
    // parameter editor below them.
    tree_ = new QTreeWidget;
    tree_->setObjectName("tree");
    tree_->setHeaderHidden(true);
    tree_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    tree_->setContextMenuPolicy(Qt::CustomContextMenu);
    leftTabs_ = new QTabWidget;
    leftTabs_->setObjectName("leftTabs");
    leftTabs_->setDocumentMode(true);
    leftTabs_->addTab(tree_, dpIcon("tree", IconStyle::Geometry),
                      tr("Features"));
    leftTabs_->addTab(buildLayers(), dpIcon("layers", IconStyle::Geometry),
                      tr("Layers"));
    params_ = new ParamPanel(core_, *tools_);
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
}

// @impl 0f87-6b19-a995-59a9
void MainWindow::buildStatusBar()
{
    // Left to right: feedback, what is under the mouse, the command's
    // message, the mouse position, scale, units.
    feedback_ = new QLabel;
    hovered_ = new QLabel;
    prompt_ = new QLabel;
    position_ = new QLabel;
    position_->setMinimumWidth(160);
    auto dropUp = [this](const char *name, const QString &tip,
                         void (MainWindow::*fill)()) {
        auto *b = new QToolButton;
        b->setObjectName(name);
        b->setAutoRaise(true);
        b->setPopupMode(QToolButton::InstantPopup);
        b->setMenu(new QMenu(b));
        b->setToolTip(tip);
        connect(b->menu(), &QMenu::aboutToShow, this, fill);
        new DropUp(b);
        return b;
    };
    // @impl 0f87-6b1a-4b77-d8f3
    scale_ = dropUp("scale", tr("The scale of the view on paper: choose one"),
                    &MainWindow::fillScales);
    // @impl 0f87-6b1a-6f21-b251
    units_ = dropUp("units",
                    tr("The unit system and the length unit of the drawing: "
                       "choose them"),
                    &MainWindow::fillUnits);
    // @impl 0f87-6b29-60dd-3a93
    recording_ = new QLabel("<span style='color:#d02020'>&#9679;</span> " +
                            tr("Recording macro"));
    recording_->setObjectName("recording");
    recording_->setToolTip(tr("What you change is being recorded: Macro > "
                              "Stop Recording saves it"));
    recording_->hide();
    statusBar()->addWidget(feedback_, 2);
    statusBar()->addWidget(hovered_, 1);
    statusBar()->addWidget(prompt_, 3);
    for (QWidget *w : std::initializer_list<QWidget *>{recording_, position_,
                                                       scale_, units_})
        statusBar()->addPermanentWidget(w);
}

void MainWindow::connectTools()
{
    connect(tools_, &ToolController::hovered, hovered_, &QLabel::setText);
    connect(tools_, &ToolController::prompt, prompt_, &QLabel::setText);
    connect(tools_, &ToolController::moved, this, [this](QPointF w) {
        // As many decimals as a pixel is worth.
        const int d = std::clamp(
            int(std::ceil(-std::log10(1 / port_->scale()))), 0, 6);
        position_->setText(QString("x %1  y %2")
                               .arg(w.x(), 0, 'f', d)
                               .arg(w.y(), 0, 'f', d));
    });
    connect(tools_, &ToolController::toolChanged, this,
            &MainWindow::showTool);
    connect(port_, &ViewPort::changed, this, &MainWindow::updateStatus);
    connect(viewer_, &Viewer::contextMenuAsked, this,
            [this](const std::string &id, QPoint at) {
                contextMenu(id)->exec(at);
            });
    connect(params_, &ParamPanel::feedback, feedback_, &QLabel::setText);
    connect(params_, &ParamPanel::prompt, prompt_, &QLabel::setText);
}

void MainWindow::connectTree()
{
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
}

void MainWindow::showTool()
{
    for (auto &[key, action] : keyed_)
        action->setChecked(key == tools_->toolKey());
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
    undo_->setEnabled(core_.canUndo());
    redo_->setEnabled(core_.canRedo());
    QString name = core_.path().isEmpty()
                       ? tr("Untitled")
                       : QFileInfo(core_.path()).fileName();
    setWindowTitle(name + "[*] - draftpad");
    setWindowModified(core_.modified());
    updateStatus();
    // @impl 0f87-6b19-b5f8-d7f9
    if (core_.overCount() > 0)
        feedback_->setText(
            tr("Over-constrained: %n constraint(s) in red cannot hold",
               nullptr, int(core_.overCount())));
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
            new DeletionPanel(core_, *tools_, command, p, conflicts, this);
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

void MainWindow::updateStatus()
{
    units_->setText(tr("%1 · %2")
                        .arg(isImperial(core_.unit())
                                 ? tr("Imperial")
                                 : tr("SI"),
                             core_.unit()));
    scale_->setText(tr("Scale %1").arg(port_->ratioText()));
    undoView_->setEnabled(port_->canUndo());
    redoView_->setEnabled(port_->canRedo());
}

bool MainWindow::openFile(const QString &path)
{
    if (!letGo())
        return false;
    if (!core_.run("document.open", {{"path", path.toStdString()}}))
        return false;
    tools_->showAll();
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
    // Chosen in a dialog, which asked before replacing a file.
    if (!path.isEmpty())
        p = {{"path", path.toStdString()}, {"force", true}};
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
    if (letMacroGo() && letGo())
        e->accept();
    else
        e->ignore();
}
