// The menus and the toolbars: what each action runs. The Macro menu is in
// Macros.cpp.
#include "MainWindow.h"

#include "Icons.h"
#include "Settings.h"
#include "Styles.h"

#include <QAction>
#include <QActionGroup>
#include <QFileDialog>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QSettings>
#include <QToolBar>
#include <QToolButton>

#include <cmath>
#include <set>

using json = nlohmann::json;

namespace {

/// The icon and the tip of an action, for its button.
QAction *dressed(QAction *a, const char *icon, const QString &tip)
{
    a->setIcon(dpIcon(icon, IconStyle::Geometry));
    a->setToolTip(tip);
    return a;
}

} // namespace

// @impl 0f87-6b19-a995-59a9
void MainWindow::buildMenus()
{
    // @impl 0f87-6b1a-4e71-9b27
    // The standard toolbar: file, history, clipboard.
    QToolBar *standard = addToolBar(tr("Standard"));
    standard->setObjectName("standard");
    buildFileMenu(*standard);
    buildEditMenu(*standard);
    buildViewMenu();
    buildSelectTool();
    buildGeometryMenu();
    // @impl 0f87-6b19-b5f8-84b4
    // Constraints get a row of their own, below the others.
    addToolBarBreak();
    buildPluginMenu("constraint", tr("&Constraints"), tr("Constraints"));
    buildPluginMenu("annotation", tr("&Annotations"), tr("Annotations"));
    buildMacroMenu();
    buildHelpMenu();
}

void MainWindow::buildFileMenu(QToolBar &bar)
{
    QMenu *file = menuBar()->addMenu(tr("&File"));
    const QString drawings = tr("Drawings (*.json)");
    QAction *newFile =
        file->addAction(tr("&New"), QKeySequence::New, this, [this] {
            if (letGo()) // @impl 0f87-6b1a-783f-f0ed
                core_.run("document.new",
                          {{"unit",
                            ViewSettings::current().unit.toStdString()}});
        });
    QAction *open = file->addAction(
        tr("&Open..."), QKeySequence::Open, this, [this, drawings] {
            const QString path = QFileDialog::getOpenFileName(
                this, tr("Open a drawing"), QString(),
                drawings + ";;" + tr("All files (*)"));
            if (!path.isEmpty())
                openFile(path);
        });
    // @impl 0f87-6b20-1f08-9f13
    // Open Recent: filled when it shows, so it is always the list as
    // saved.
    QMenu *recent = file->addMenu(tr("Open &Recent"));
    recent->setObjectName("recent");
    fillRecent(recent, Recent::Drawings, tr("No recent drawings"),
               [this](const QString &path) { return openFile(path); });
    QAction *save = file->addAction(tr("&Save"), QKeySequence::Save, this,
                                    [this] { saveFile(); });
    file->addAction(tr("Save &As..."), QKeySequence::SaveAs, this,
                    [this, drawings] {
                        const QString path = QFileDialog::getSaveFileName(
                            this, tr("Save the drawing as"), core_.path(),
                            drawings);
                        if (!path.isEmpty())
                            saveFile(path);
                    });
    // @impl 0f87-6b20-2726-41f3
    file->addSeparator();
    file->addAction(tr("Export &PDF..."), this, &MainWindow::askExportPdf)
        ->setObjectName("exportPdf");
    file->addAction(tr("&Print..."), QKeySequence::Print, this,
                    &MainWindow::printDrawing)
        ->setObjectName("print");
    file->addSeparator();
    file->addAction(tr("&Close"), QKeySequence::Close, this, [this] {
        if (letGo())
            core_.run("document.close");
    });
    file->addSeparator();
    file->addAction(tr("E&xit"), QKeySequence::Quit, this,
                    [this] { close(); });
    bar.addAction(dressed(newFile, "new", tr("New drawing")));
    bar.addAction(dressed(open, "open", tr("Open a drawing")));
    bar.addAction(dressed(save, "save", tr("Save the drawing")));
    bar.addSeparator();
}

void MainWindow::buildEditMenu(QToolBar &bar)
{
    QMenu *edit = edit_ = menuBar()->addMenu(tr("&Edit"));
    auto add = [this, edit](const QString &text, const QKeySequence &keys,
                            const char *name, auto run) {
        QAction *a = edit->addAction(text, keys, this, run);
        a->setObjectName(name);
        return a;
    };
    undo_ = add(tr("&Undo"), QKeySequence::Undo, "undo",
                [this] { core_.run("edit.undo"); });
    redo_ = add(tr("&Redo"), QKeySequence::Redo, "redo",
                [this] { core_.run("edit.redo"); });
    edit->addSeparator();
    // @impl 0f87-6b19-fa5e-d130
    // Cut is a deletion: what depends on it is asked about.
    cut_ = add(tr("Cu&t"), QKeySequence::Cut, "cut", [this] {
        runDeletion("edit.cut", {{"ids", core_.selectedFeatures()}},
                    [this] { core_.setSelection({}); });
    });
    copy_ = add(tr("&Copy"), QKeySequence::Copy, "copy", [this] {
        core_.run("edit.copy", {{"ids", core_.selectedFeatures()}});
    });
    paste_ = add(tr("&Paste"), QKeySequence::Paste, "paste",
                 [this] { runAndSelect("edit.paste", json::object()); });
    // @impl 0f87-6b19-fc44-7cc4
    // Duplicate: a copy moved by 5% of the view, right and down,
    // selected to be moved on.
    duplicate_ = add(
        tr("&Duplicate"), QKeySequence(Qt::CTRL | Qt::Key_D), "duplicate",
        [this] {
            const QSizeF by = 0.05 * port_->size() / port_->scale();
            runAndSelect("edit.duplicate",
                         {{"ids", core_.selectedFeatures()},
                          {"offset", {by.width(), -by.height()}}});
        });
    dressed(duplicate_, "duplicate",
            tr("Duplicate: copies the selection, without its constraints, a "
               "little right and down"));
    // Delete is no item of the Edit menu, only a key.
    delete_ = new QAction(tr("Delete"), this);
    delete_->setObjectName("delete");
    delete_->setShortcuts({QKeySequence::Delete, Qt::Key_Backspace});
    delete_->setIcon(dpIcon("trash", IconStyle::Geometry));
    connect(delete_, &QAction::triggered, this, &MainWindow::deleteSelection);
    addAction(delete_);
    for (QAction *a : {cut_, copy_, delete_, duplicate_})
        a->setEnabled(false);
    bar.addAction(dressed(undo_, "undo", tr("Undo")));
    bar.addAction(dressed(redo_, "redo", tr("Redo")));
    bar.addSeparator();
    bar.addAction(dressed(cut_, "cutClip", tr("Cut")));
    bar.addAction(dressed(copy_, "copy", tr("Copy")));
    bar.addAction(dressed(paste_, "paste", tr("Paste")));
}

void MainWindow::runAndSelect(const std::string &command, const json &params)
{
    // What was made is selected, to be moved or used at once.
    const auto r = core_.run(command, params);
    if (!r)
        return;
    std::vector<std::string> made;
    for (const json &f : r->at("created"))
        made.push_back(f.is_object() ? f["id"].get<std::string>()
                                     : f.get<std::string>());
    core_.setSelection(made);
}

void MainWindow::buildViewMenu()
{
    QMenu *view = menuBar()->addMenu(tr("&View"));
    QToolBar *bar = addToolBar(tr("View"));
    bar->setObjectName("viewBar");
    auto add = [this, view](const QString &text, const QKeySequence &keys,
                            const char *name, const char *icon, auto run) {
        QAction *a = view->addAction(text, keys, this, run);
        a->setObjectName(name);
        a->setIcon(dpIcon(icon, IconStyle::Geometry));
        return a;
    };
    QAction *fitAll = add(tr("&Fit All In"), QKeySequence(Qt::Key_F),
                          "fitAll", "reframe", [this] { tools_->showAll(); });
    zoomSel_ = add(tr("&Zoom on Selection"),
                   QKeySequence(Qt::SHIFT | Qt::Key_F), "zoomSelection",
                   "zoomSelection", [this] { tools_->showSelection(); });
    zoomSel_->setEnabled(false);
    view->addSeparator();
    undoView_ = add(tr("Undo &View Change"),
                    QKeySequence(Qt::ALT | Qt::Key_Left), "undoView",
                    "viewBack", [this] { port_->undo(); });
    redoView_ = add(tr("Redo View C&hange"),
                    QKeySequence(Qt::ALT | Qt::Key_Right), "redoView",
                    "viewForward", [this] { port_->redo(); });
    for (QAction *a : {fitAll, undoView_, redoView_})
        bar->addAction(a);
    bar->addSeparator();
    view->addSeparator();
    buildShowing(*view, *bar);
    view->addSeparator();
    view->addAction(tr("&Scale..."), scale_, &QToolButton::showMenu);
    view->addAction(tr("&Units..."), units_, &QToolButton::showMenu);
    // @impl 0f87-6b22-5a9a-6a83
    add(tr("St&yles..."), {}, "styles", "styles",
        [this] {
            editStyles(this, [this] { viewer_->update(); });
            params_->rebuild(); // the default color there
        })
        ->setToolTip(tr("How each kind of entity is drawn by default, on "
                        "the screen and in print"));
    add(tr("Se&ttings..."), {}, "settings", "settings", [this] {
        if (editSettings(this))
            applyRenderer();
    });
}

// @impl 0f87-6b1a-a49c-c727
void MainWindow::buildShowing(QMenu &view, QToolBar &bar)
{
    // Hide/Show switches each selected element between the shown world
    // and the hidden one; the view shows one world at a time, the hidden
    // layers or not, the other tabs' geometry or not.
    hideShow_ = view.addAction(tr("&Hide/Show"), this, [this] {
        const std::vector<std::string> ids = core_.selectedFeatures();
        if (ids.empty())
            return;
        core_.setSelection({});
        core_.run("feature.hide", {{"ids", ids}});
    });
    hideShow_->setObjectName("hideShow");
    dressed(hideShow_, "hideShow",
            tr("Hide/Show: the selected elements go to the other world, the "
               "hidden one or the shown one"));
    hideShow_->setEnabled(false);
    bar.addAction(hideShow_);
    auto showing = [&](const QString &text, const char *name,
                       const char *icon, const QString &tip,
                       bool Core::Showing::*flag) {
        QAction *a = dressed(view.addAction(text), icon, tip);
        a->setObjectName(name);
        a->setCheckable(true);
        a->setChecked(core_.showing().*flag);
        connect(a, &QAction::toggled, this, [this, flag](bool on) {
            Core::Showing s = core_.showing();
            s.*flag = on;
            core_.setShowing(s);
        });
        // A script may change it too.
        connect(&core_, &Core::changed, a, [this, a, flag] {
            a->setChecked(core_.showing().*flag);
        });
        bar.addAction(a);
    };
    showing(tr("Show the Hidden &World"), "hiddenWorld", "swapSpace",
            tr("The hidden elements, or the shown ones"),
            &Core::Showing::hidden);
    showing(tr("Show &All Layers"), "allLayers", "allLayers",
            tr("The hidden layers too"), &Core::Showing::allLayers);
    showing(tr("Show &Other Tabs"), "otherTabs", "otherTabs",
            tr("Other tabs' geometry, faint, to snap to"),
            &Core::Showing::otherTabs);
}

// @impl 0f87-6b19-e55e-79df
void MainWindow::buildSelectTool()
{
    // In a toolbar of its own and the Edit menu: on by default, and again
    // when another command ends; it selects and drags.
    QToolBar *bar = addToolBar(tr("Selection"));
    bar->setObjectName("selection");
    auto *select = new QAction(tr("Select"), this);
    select->setObjectName("select");
    select->setCheckable(true);
    select->setChecked(true);
    dressed(select, "select",
            tr("Select: click to select, shift or control to add; drag to "
               "move"));
    select->setStatusTip(select->toolTip());
    connect(select, &QAction::triggered, this, [this] {
        tools_->setTool(Tool::Select);
        viewer_->setFocus();
    });
    bar->addAction(select);
    edit_->addSeparator();
    edit_->addAction(select);
    keyed_["select"] = select;
}

// --- the tools -------------------------------------------------------

QAction *MainWindow::addToolAction(QToolBar &bar, QMenu &menu,
                                   const QString &key, const QString &name,
                                   const QIcon &icon, const QString &tip,
                                   std::function<void(bool)> start)
{
    auto *a = new QAction(icon, name, this);
    a->setCheckable(true);
    a->setToolTip(tip);
    a->setStatusTip(tip);
    connect(a, &QAction::triggered, this, [this, start] {
        start(false);
        viewer_->setFocus();
    });
    bar.addAction(a);
    menu.addAction(a);
    QWidget *button = bar.widgetForAction(a);
    button->installEventFilter(this);
    keepOn_[button] = [start] { start(true); };
    keyed_[key] = a;
    return a;
}

// @impl 0f87-6b19-a995-dd7a
// The feature toolbar, and the Geometry menu with the same commands: a
// click runs one once, a double click keeps it on.
// @impl 0f87-6b19-fc44-7cc4
// Another toolbar, the geometric operations, and their group in the menu.
void MainWindow::buildGeometryMenu()
{
    QMenu *menu = menuBar()->addMenu(tr("&Geometry"));
    QToolBar *features = addToolBar(tr("Features"));
    features->setObjectName("features");
    QToolBar *operations = addToolBar(tr("Operations"));
    operations->setObjectName("operations");
    auto add = [&](QToolBar *bar, Tool tool, const QString &name,
                   const QString &what) {
        const char *key = toolName(tool);
        QAction *a = addToolAction(
            *bar, *menu, key, name, dpIcon(key, IconStyle::Geometry),
            name + ": " + what +
                tr(" (click once for one, twice to keep it on; Escape "
                   "ends)"),
            [this, tool](bool keep) { tools_->setTool(tool, keep); });
        a->setObjectName(key);
        actions_[tool] = a;
    };
    menu->addSection(tr("Create"));
    add(features, Tool::Point, tr("Point"), tr("a point where you click"));
    add(features, Tool::Line, tr("Line"), tr("a segment between two points"));
    add(features, Tool::Circle, tr("Circle"),
        tr("its center, then a point on it"));
    add(features, Tool::Arc, tr("Arc"),
        tr("its center, its start, its end, counterclockwise"));
    add(features, Tool::Polyline, tr("Polyline"),
        tr("connected segments, and arcs where you drag"));
    menu->addSection(tr("Operations"));
    add(operations, Tool::Split, tr("Split"),
        tr("cuts a line, circle or arc where you click on it"));
    add(operations, Tool::Cut, tr("Cut"),
        tr("cuts a line, circle or arc where another crosses it"));
    add(operations, Tool::Relimit, tr("Relimit"),
        tr("cuts, and keeps the part you click"));
    add(operations, Tool::Symmetry, tr("Symmetry"),
        tr("copies features about an axis or a center"));
    buildWallTools(*operations, *menu);
    auto *keep = new QAction(tr("Keep Symmetric"), this);
    keep->setObjectName("keepSymmetric");
    keep->setIcon(dpIcon("symmetric", IconStyle::Constraint));
    keep->setCheckable(true);
    keep->setToolTip(tr("Keep Symmetric: what Symmetry makes stays "
                        "symmetric, by a constraint; otherwise it is a "
                        "one-time copy"));
    connect(keep, &QAction::toggled, tools_,
            &ToolController::setKeepSymmetric);
    operations->addAction(keep);
    menu->addAction(keep);
    operations->addSeparator();
    operations->addAction(duplicate_);
    menu->addAction(duplicate_);
}

void MainWindow::buildWallTools(QToolBar &bar, QMenu &menu)
{
    // These ask for a width first, and then stay on until Escape.
    auto add = [&](Tool tool, const QString &name, const QString &what,
                   void (MainWindow::*start)(Tool)) {
        const char *key = toolName(tool);
        QAction *a = addToolAction(
            bar, menu, key, name, dpIcon(key, IconStyle::Geometry),
            name + "...: " + what + tr(" (Escape ends)"),
            [this, start, tool](bool) { (this->*start)(tool); });
        a->setObjectName(key);
        keepOn_.erase(bar.widgetForAction(a));
        actions_[tool] = a;
    };
    // @impl 0f87-6b22-88ef-7110
    add(Tool::Wall, tr("Wall"),
        tr("gives the selected lines, or those you then click, a width"),
        &MainWindow::startWalls);
    // @impl 0f87-6b23-d30e-854b
    add(Tool::Opening, tr("Opening"),
        tr("makes openings in the walls you then click"),
        &MainWindow::startOpenings);
    add(Tool::Door, tr("Door"),
        tr("puts doors in the walls you then click, opening on the side you "
           "click; shift hinges them at the other side"),
        &MainWindow::startOpenings);
    add(Tool::Window, tr("Window"),
        tr("puts windows in the walls you then click"),
        &MainWindow::startOpenings);
}

// @impl 0f87-6b22-88ef-7110
void MainWindow::startWalls(Tool tool)
{
    // From the wall selected, if one is; else as the last time.
    QSettings q;
    walls::Settings from{q.value("wall/width", "200 mm").toString(),
                         q.value("wall/side", "center").toString()};
    for (const std::string &id : core_.selection())
        if (const Shape *s = core_.shape(id); s && s->isWall()) {
            const json props = s->data.value("props", json::object());
            from = {QString::number(props.value("width", 0.0), 'g', 10) +
                        " " + core_.unit(),
                    QString::fromStdString(props.value("side", "center"))};
            break;
        }
    const auto chosen = walls::ask(this, from, core_.unit());
    if (!chosen) {
        showTool(); // the button went down by itself
        return;
    }
    q.setValue("wall/width", chosen->width);
    q.setValue("wall/side", chosen->side);
    tools_->setWall(*chosen);
    tools_->setTool(tool, tools_->selectedForWalls().empty());
}

// @impl 0f87-6b23-d30e-854b
void MainWindow::startOpenings(Tool tool)
{
    // The last width of that kind.
    QSettings q;
    const std::string kind = toolName(tool);
    const QString key = "opening/" + QString::fromStdString(kind);
    const QString usual = tool == Tool::Window ? "1200 mm" : "900 mm";
    const QString width = walls::askOpening(
        this, kind, q.value(key, usual).toString(), core_.unit());
    if (width.isEmpty()) {
        showTool();
        return;
    }
    q.setValue(key, width);
    tools_->setOpeningWidth(width);
    tools_->setTool(tool, true);
}

// @impl 0f87-6b19-b5f8-84b4
void MainWindow::buildPluginMenu(const std::string &group,
                                 const QString &menuName,
                                 const QString &barName)
{
    // From the tools the plugins describe.
    QMenu *menu = menuBar()->addMenu(menuName);
    QToolBar *bar = addToolBar(barName);
    bar->setObjectName(QString::fromStdString(group) + "s");
    const IconStyle style = group == "constraint" ? IconStyle::Constraint
                                                  : IconStyle::Annotation;
    auto text = [](const json &t, const char *key) {
        return QString::fromStdString(t.value(key, ""));
    };
    for (const json &t : core_.tools()) {
        if (t.value("group", "") != group)
            continue;
        const QString name = text(t, "name"), label = text(t, "label");
        addToolAction(*bar, *menu, "tool:" + name, label, dpIcon(name, style),
                      label + ": " + text(t, "description") +
                          tr(" (click once for one, twice to keep it on)"),
                      [this, t](bool keep) {
                          tools_->setPluginTool(t, keep);
                      });
    }
    menu->setEnabled(!menu->isEmpty());
}

void MainWindow::buildHelpMenu()
{
    QMenu *help = menuBar()->addMenu(tr("&Help"));
    help->addAction(
        dpIcon("help", IconStyle::Geometry), tr("&About draftpad"), this,
        [this] {
            const QString socket = core_.socketPath();
            const QString reach =
                socket.isEmpty()
                    ? tr("Scripts cannot reach this drawing: no socket.")
                    : tr("Scripts and agents reach this drawing on "
                         "<tt>%1</tt>.")
                          .arg(socket.toHtmlEscaped());
            QMessageBox::about(
                this, tr("About draftpad"),
                tr("<b>draftpad</b>, a 2D parametric drafting program.") +
                    "<p>" + reach);
        });
}

// --- the menus of the status bar and of a feature --------------------

void MainWindow::fillScales()
{
    QMenu *menu = scale_->menu();
    menu->clear();
    for (const ScaleChoice &c : scalesFor(core_.unit())) {
        QAction *a = menu->addAction(c.label);
        a->setCheckable(true);
        a->setChecked(std::abs(port_->ratio() / c.ratio - 1) < 1e-3);
        double ratio = c.ratio;
        connect(a, &QAction::triggered, this,
                [this, ratio] { port_->setRatio(ratio); });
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
        a->setChecked(props.value("constraint", json()) != false);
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
