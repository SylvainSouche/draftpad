// Editing: the tree, the parameter editor, tabs and layers, files, what
// a deletion asks.
#include "SelfTest.h"

#include "DeletionPanel.h"
#include "Graphics.h"
#include "Plane.h"
#include "Settings.h"
#include "Symbols.h"

#include <dp/Session.h>

#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QTabBar>
#include <QTabWidget>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>

using json = nlohmann::json;

using testinput::click;
using testinput::key;
using testinput::mouse;

namespace {

constexpr auto gap = plane::distance;

} // namespace

// An input replaced from the parameter editor.
void SelfTest::inputReplaced()
{
    core.run("feature.create", {{"type", "point"}, {"name", "D4"},
                                {"params", {300, 310}}});
    core.setSelection({shapeNamed("DL")->id});
    int inputRow = -1;
    for (int r = 0; r < params.rowCount(); ++r)
        if (params.item(r, 0)->text() == "input 1")
            inputRow = r;
    check("inputs in the parameter editor",
          inputRow >= 0 && params.item(inputRow, 1)->text() == "D1");
    window.params().replaceInput(0);
    click(&v, port.toScreen({300, 310}));
    const Shape *dl4 = shapeNamed("DL");
    check("input replaced by a click",
          dl4 && gap(dl4->a, {300, 310}) < 1e-6 && !tools.picker &&
              dl4->data["refs"][0] == json(shapeNamed("D4")->id));
    core.run("edit.undo");
    window.params().replaceInput(0);
    key(&v, Qt::Key_Escape);
    check("Escape gives up replacing", !tools.picker);
    core.setSelection({});
}

// The frame: Origin and the axes, selectable.
void SelfTest::frame()
{
    port.set({{0, 0}, 10}, false);
    core.setSelection({});
    int features = int(core.shapes().size());
    click(&v, port.toScreen({0, 0}));
    check("select the origin",
          core.selection() == std::vector<std::string>{"frame:origin"} &&
              params.rowCount() >= 1 && params.item(0, 1)->text() == "Origin");
    key(&v, Qt::Key_Delete);
    check("the origin is not deleted",
          int(core.shapes().size()) == features &&
              core.selection().size() == 1);
    // A command takes it as its first point.
    window.toolAction(Tool::Line)->trigger();
    click(&v, port.toScreen({-12, -9}));
    const Shape *fromO = newest("line");
    check("a line from the selected origin",
          fromO && fromO->data["refs"][0] == json({{"frame", "origin"}}));
    // An axis, on the drawing's reference or on the overlay.
    click(&v, port.toScreen({0, 0}) + QPointF(25, 0));
    check("select the x axis",
          core.selection() == std::vector<std::string>{"frame:x-axis"});
    click(&v, QPointF(marks::kRuler + 34, v.height() - 34 - 20),
          Qt::ShiftModifier);
    check("and the y axis on the overlay", core.selection().size() == 2 &&
                                               core.selected("frame:y-axis"));
    core.setSelection({"frame:x-axis"});
    window.toolAction("tool:parallel")->trigger();
    click(&v, port.toScreen({-6, -4.5}));
    const Shape *par = newest("parallel");
    check("parallel to the selected axis",
          par && par->data["refs"][0] == json({{"frame", "x-axis"}}));
    core.run("edit.undo");
    // Collinear with the axis: the line's far end goes onto it.
    core.setSelection({"frame:x-axis"});
    window.toolAction("tool:collinear")->trigger();
    click(&v, port.toScreen({-6, -4.5}));
    const Shape *col = newest("collinear");
    const Shape *onAxis = newest("line");
    check("collinear with the selected axis",
          col && col->data["refs"][0] == json({{"frame", "x-axis"}}) &&
              onAxis && std::abs(onAxis->b.y()) < 1e-6 &&
              std::abs(onAxis->b.x()) > 1);
    core.run("edit.undo");
    core.run("edit.undo");

    // Delete: what nothing depends on goes at once.
    core.setSelection({idOf("P")});
    window.findChild<QAction *>("delete")->trigger();
    check("delete", !shapeNamed("P") && core.selection().empty());

    // Save, then open again: the same drawing, not modified.
    QTemporaryDir dir;
    QString path = QDir(dir.path()).filePath("t.json");
    std::size_t n = core.shapes().size();
    check("modified before saving", core.modified());
    window.saveFile(path);
    check("saved", !core.modified() && core.path() == path);
    core.run("document.new");
    window.openFile(path);
    check("reopened", core.shapes().size() == n && !core.modified());

    // Open Recent: the last 5 drawings saved or opened, newest first.
    clearRecentFiles();
    auto drawing = [&](int i) {
        return QFileInfo(QDir(dir.path()).filePath(
                             QString("r%1.json").arg(i)))
            .absoluteFilePath();
    };
    for (int i = 0; i < 6; ++i)
        window.saveFile(drawing(i));
    QStringList recent = recentFiles();
    check("recent: the last 5 saved, newest first",
          recent.size() == 5 && recent.front() == drawing(5) &&
              !recent.contains(drawing(0)));
    auto *recentMenu = window.findChild<QMenu *>("recent");
    auto entry = [&](int k) -> QAction * {
        if (!recentMenu)
            return nullptr;
        emit recentMenu->aboutToShow();
        QList<QAction *> acts = recentMenu->actions();
        return k < acts.size() ? acts[k] : nullptr;
    };
    QAction *third = entry(2);
    check("recent: the menu lists them",
          third && third->text() == "&3 r3.json");
    if (third)
        third->trigger();
    check("recent: an entry opens it, and comes first",
          core.path() == drawing(3) && recentFiles().front() == drawing(3));
    // One whose file is gone leaves the list when chosen.
    QFile::remove(drawing(1));
    if (QAction *gone = entry(4); gone && gone->text() == "&5 r1.json")
        gone->trigger();
    check("recent: a missing drawing leaves the list",
          recentFiles().size() == 4 && !recentFiles().contains(drawing(1)) &&
              core.path() == drawing(3));
    if (entry(0)) // Clear Menu comes last.
        recentMenu->actions().back()->trigger();
    check("recent: Clear Menu empties it", recentFiles().isEmpty());

    // Macros: record a line drawn, a copy pasted, an undo and a drag;
    // replay them on a new drawing.
    {
        clearRecentFiles(Recent::Macros);
        auto action = [&](const char *name) {
            return window.findChild<QAction *>(name);
        };
        auto *light = window.findChild<QLabel *>("recording");
        QAction *record = action("recordMacro");
        const QString file =
            QFileInfo(QDir(dir.path()).filePath("m.lua")).absoluteFilePath();
        auto told = [&] { // the message shown, closed
            auto *box = window.findChild<QMessageBox *>("macroProblem");
            const QString text = box ? box->informativeText() : QString();
            delete box;
            return text;
        };
        auto lines = [&] {
            std::vector<QPointF> v;
            for (const Shape &s : core.shapes())
                if (s.type == "line") {
                    v.push_back(s.a);
                    v.push_back(s.b);
                }
            return v;
        };
        core.run("document.new");
        port.set({{0, 0}, 10}, false);
        check("macro: not recording at first",
              light->isHidden() && !action("discardMacro")->isEnabled() &&
                  record->text() == "&Start Recording");
        record->trigger();
        check("macro: recording shows",
              !light->isHidden() && action("discardMacro")->isEnabled() &&
                  record->text() == "&Stop Recording...");
        record->trigger();
        check("macro: nothing recorded, no file asked",
              light->isHidden() && recentFiles(Recent::Macros).isEmpty());
        record->trigger();
        window.toolAction(Tool::Line)->trigger();
        click(&v, port.toScreen({0, 0}));
        click(&v, port.toScreen({10, 0}));
        key(&v, Qt::Key_Escape);
        key(&v, Qt::Key_Escape);
        std::string line;
        for (const Shape &s : core.shapes())
            if (s.type == "line")
                line = s.id;
        core.setSelection({line});
        action("copy")->trigger();
        action("paste")->trigger();
        core.run("feature.create",
                 {{"type", "point"}, {"name", "Gone"}, {"params", {5, 5}}});
        core.run("edit.undo");
        core.setSelection({});
        // One of the lines, by its middle.
        mouse(&v, QEvent::MouseButtonPress, port.toScreen({5, 0}),
              Qt::LeftButton, Qt::LeftButton);
        for (int i = 1; i <= 4; ++i)
            mouse(&v, QEvent::MouseMove, port.toScreen({5, i * 1.0}),
                  Qt::NoButton, Qt::LeftButton);
        mouse(&v, QEvent::MouseButtonRelease, port.toScreen({5, 4}),
              Qt::LeftButton, Qt::NoButton);
        const std::vector<QPointF> drawn = lines();
        window.askMacroPath = [] { return QString(); };
        record->trigger();
        check("macro: canceled, still recording", !light->isHidden());
        window.askMacroPath = [&] {
            return QDir(dir.path()).filePath("none/m.lua");
        };
        record->trigger();
        check("macro: not written, still recording",
              !light->isHidden() && !told().isEmpty());
        window.askMacroPath = [&] { return file; };
        record->trigger();
        QFile written(file);
        const QByteArray text = written.open(QIODevice::ReadOnly)
                                    ? written.readAll()
                                    : QByteArray();
        check("macro: saved, what was undone left out",
              light->isHidden() && text.contains("dp.edit.paste") &&
                  text.count("dp.feature.move") == 1 &&
                  !text.contains("undo") && !text.contains("Gone"),
              text);
        core.run("document.new");
        const bool ran = window.runMacro(file);
        const std::vector<QPointF> again = lines();
        bool same = ran && drawn.size() == 4 && again.size() == 4;
        for (std::size_t i = 0; same && i < 4; ++i)
            same = gap(drawn[i], again[i]) < 1e-6;
        check("macro: replays on a new drawing", same, told() + text);
        core.run("edit.undo");
        check("macro: undone in one step",
              core.shapes().empty() && !core.canUndo());
        // The last run come first in Run Recent.
        auto *recentMacros = window.findChild<QMenu *>("recentMacros");
        emit recentMacros->aboutToShow();
        check("macro: Run Recent lists it",
              recentMacros->actions().front()->text() == "&1 m.lua" &&
                  recentFiles().isEmpty());
        recentMacros->actions().front()->trigger();
        check("macro: Run Recent runs it", lines().size() == 4);
        core.run("edit.undo");
        // One that fails says why, and changes nothing.
        QFile bad(QDir(dir.path()).filePath("bad.lua"));
        if (bad.open(QIODevice::WriteOnly))
            bad.write("dp.feature.create{type = 'point', params = {1, 2}}\n"
                      "error('not here')\n");
        bad.close();
        const bool failed = !window.runMacro(bad.fileName());
        const QString why = told();
        check("macro: a failing one changes nothing, says why",
              failed && core.shapes().empty() &&
                  why.contains("not here") && why.contains("bad.lua:2"),
              why);
        record->trigger();
        action("discardMacro")->trigger();
        check("macro: discarded", light->isHidden());
        window.askMacroPath = nullptr;
        clearRecentFiles(Recent::Macros);
        core.run("document.new"); // nothing unsaved to ask about
        window.openFile(drawing(3));
    }

    // The origin reference is drawn, red.
    port.set({{0, 0}, 10}, false);
    QImage img = v.grab().toImage();
    QPointF o = port.toScreen({0, 0}) * img.devicePixelRatio();
    QColor c = img.pixelColor(int(o.x() + 20 * img.devicePixelRatio()),
                              int(o.y()));
    check("origin reference", c.red() > 150 && c.green() < 120);
}

// Tabs and layers.
void SelfTest::tabs()
{
    // @impl 0f87-6b19-fa5e-d130
    QTabBar &sheets = window.sheets();
    check("one tab", sheets.count() == 1 && sheets.tabText(0) == "Default");
    const Shape *line1 = shapeNamed("Line1");
    QPointF end1 = line1 ? line1->b : QPointF();
    window.findChild<QToolButton *>("addSheet")->click();
    check("new tab", sheets.count() == 2 && sheets.currentIndex() == 1 &&
                         sheets.tabText(1) == "Tab2" &&
                         core.activeTab().name == "Tab2");
    check("its layers", window.layers().topLevelItemCount() == 1 &&
                            window.layers().topLevelItem(0)->text(1) ==
                                "Default");
    check("tab folders", tree.topLevelItemCount() == 3 + 2 &&
                             tree.topLevelItem(4)->font(0).bold());
    // The other tab's geometry: not selected on the canvas, but taken
    // by a tool.
    const QPointF start1 = port.toScreen(line1 ? line1->a : end1);
    click(&v, (port.toScreen(end1) + start1) / 2);
    check("another tab's geometry is not selected", core.selection().empty());
    window.toolAction(Tool::Line)->trigger();
    click(&v, port.toScreen(end1));
    click(&v, port.toScreen(end1 + QPointF(7, 9)));
    const Shape *across = core.shapes().empty() ? nullptr
                                                : &core.shapes().back();
    for (const Shape &s : core.shapes())
        if (s.type == "line" && s.tab == core.activeTab().id)
            across = &s;
    const Shape *from =
        across ? core.shape(across->data["refs"][0].is_string()
                                ? across->data["refs"][0].get<std::string>()
                                : std::string())
               : nullptr;
    check("snapped to another tab",
          across && across->tab == core.activeTab().id && from &&
              from->tab != across->tab);
    // A new layer: on top, current; a feature moves to it with the
    // parameter editor's drop-down.
    window.findChild<QToolButton *>("addLayer")->click();
    QTreeWidget &layers = window.layers();
    check("new layer", layers.topLevelItemCount() == 2 &&
                           layers.topLevelItem(0)->text(1) == "Layer2" &&
                           layers.topLevelItem(0)->font(1).bold() &&
                           core.currentLayer().name == "Layer2");
    std::string acrossId = across ? across->id : std::string();
    core.setSelection({acrossId});
    QComboBox *box = nullptr;
    for (int r = 0; r < window.params().rowCount(); ++r)
        if (window.params().item(r, 0)->text() == "layer")
            box = qobject_cast<QComboBox *>(window.params().cellWidget(r, 1));
    check("layer drop-down", box && box->count() == 2);
    if (box)
        emit box->activated(box->findText("Layer2"));
    across = core.shape(acrossId);
    check("moved to a layer",
          across && across->layer == core.currentLayer().id);
    // The eye hides a layer: still there, not shown.
    emit layers.itemClicked(layers.topLevelItem(0), 0);
    check("hidden layer", !core.currentLayer().visible &&
                              core.shape(acrossId) &&
                              !core.shown(*core.shape(acrossId)));
    emit layers.itemClicked(layers.topLevelItem(0), 0);
    // Deleting a tab deletes what is on it; undo brings it back.
    std::string tab2 = core.activeTab().id;
    QMenu *sheetMenu = window.tabMenu(tab2);
    QAction *del = sheetMenu->findChild<QAction *>("deleteTab");
    check("delete tab enabled", del && del->isEnabled());
    if (del)
        del->trigger();
    delete sheetMenu;
    check("tab deleted", sheets.count() == 1 && !core.shape(acrossId));
    core.run("edit.undo");
    check("tab back", sheets.count() == 2 && core.shape(acrossId));
    core.run("tab.move", {{"tab", tab2}, {"index", 0}});
    check("tab moved", sheets.tabText(0) == "Tab2");
    // Renamed from its menu, in place on the tab.
    QMenu *named = window.tabMenu(tab2);
    if (QAction *a = named->findChild<QAction *>("renameTab"))
        a->trigger();
    delete named;
    auto *nameEdit = window.findChild<QLineEdit *>("sheetName");
    if (nameEdit) {
        nameEdit->setText("Ground");
        emit nameEdit->editingFinished();
    }
    check("tab renamed", nameEdit && sheets.tabText(0) == "Ground");
    // The layer menu: current, visible, deleted.
    const TabInfo *second = nullptr;
    for (const TabInfo &t : core.tabs())
        if (t.id == tab2)
            second = &t;
    std::string bottom = second ? second->layers.back().id : "";
    std::string top = second ? second->layers.front().id : "";
    QMenu *lm = window.layerMenu(bottom);
    if (QAction *a = lm->findChild<QAction *>("makeCurrent"))
        a->trigger();
    delete lm;
    check("layer made current", core.currentLayer().id == bottom);
    lm = window.layerMenu(top);
    for (QAction *a : lm->actions())
        if (a->isCheckable())
            a->setChecked(false);
    delete lm;
    check("layer hidden from its menu",
          core.layer(top) && !core.layer(top)->visible);
    lm = window.layerMenu(top);
    if (QAction *a = lm->findChild<QAction *>("deleteLayer"))
        a->trigger();
    delete lm;
    check("layer deleted from its menu", !core.layer(top));
    core.run("edit.undo");
    check("default names translated",
          MainWindow::displayName("Layer7") == "Layer7" &&
              MainWindow::displayName("Roof") == "Roof");
}

// The deletion panel.
void SelfTest::deletionPanel()
{
    // @impl 0f87-6b1a-4b77-c275
    core.run("document.new");
    auto segment = [&](const char *name, QPointF a, QPointF b) {
        json refs = {{a.x(), a.y()}, {b.x(), b.y()}};
        core.run("feature.create",
                 {{"type", "line"}, {"name", name}, {"refs", refs}});
    };
    segment("L", {0, 0}, {10, 0});
    segment("M", {0, 10}, {10, 10});
    core.run("feature.create",
             {{"type", "point"}, {"name", "P"}, {"params", {5, 5}}});
    core.run("feature.create",
             {{"type", "distance"}, {"name", "D"}, {"refs", {"P", "L"}}});
    auto panelNow = [&] {
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        return window.findChild<DeletionPanel *>("deletionPanel");
    };
    // Reassign: the dependent gets a new input, clicked in the view.
    window.askDeletion = [](const json &) {
        return MainWindow::DeletionChoice::Reassign;
    };
    core.setSelection({idOf("L")});
    window.findChild<QAction *>("delete")->trigger();
    DeletionPanel *panel = panelNow();
    check("deletion panel", panel && panel->list().count() == 1 &&
                                !panel->okButton().isEnabled() &&
                                shapeNamed("L"));
    click(&v, port.toScreen({5, 10}));
    check("dependent resolved", panel && panel->okButton().isEnabled());
    if (panel)
        panel->okButton().click();
    const Shape *d = shapeNamed("D");
    check("reassigned", !shapeNamed("L") && d &&
                            d->data["refs"][1] == idOf("M") &&
                            !tools.picker);
    // Cancel changes nothing.
    segment("N", {0, 20}, {10, 20});
    core.run("feature.create",
             {{"type", "distance"}, {"name", "E"}, {"refs", {"P", "N"}}});
    core.setSelection({idOf("N")});
    window.findChild<QAction *>("delete")->trigger();
    panel = panelNow();
    click(&v, port.toScreen({5, 10}));
    if (panel)
        panel->reject();
    check("deletion cancelled", panel && shapeNamed("N") && shapeNamed("E") &&
                                    shapeNamed("E")->data["refs"][1] ==
                                        idOf("N"));
    // A dependent deleted too, whose own dependent then joins the list.
    core.run("feature.create",
             {{"type", "point"}, {"name", "Q"}, {"params", {0, 40}}});
    core.run("feature.create",
             {{"type", "line"}, {"name", "K"}, {"refs", {"Q", {10, 40}}}});
    core.run("feature.create",
             {{"type", "distance"}, {"name", "H"}, {"refs", {"P", "K"}}});
    core.setSelection({idOf("Q")});
    window.findChild<QAction *>("delete")->trigger();
    panel = panelNow();
    auto alsoDelete = [&] {
        if (auto *b = panel->findChild<QPushButton *>("deleteDependent"))
            b->click();
    };
    if (panel) {
        alsoDelete(); // K
        panel->okButton().click();
    }
    check("second-level dependent listed",
          panel && panel->list().count() == 2 && shapeNamed("Q") &&
              !panel->okButton().isEnabled());
    if (panel) {
        alsoDelete(); // H
        panel->okButton().click();
    }
    check("second-level deleted", !shapeNamed("Q") && !shapeNamed("K") &&
                                      !shapeNamed("H"));
    // Delete them too.
    window.askDeletion = [](const json &) {
        return MainWindow::DeletionChoice::Cascade;
    };
    core.setSelection({idOf("N")});
    window.findChild<QAction *>("delete")->trigger();
    check("cascade", !shapeNamed("N") && !shapeNamed("E") &&
                         shapeNamed("D"));
    window.askDeletion = nullptr;
}

// Custom attributes and graphics.
void SelfTest::attributes()
{
    // @impl 0f87-6b1c-26e7-0de1
    {
        port.set({{900, 900}, 10}, false);
        core.run("feature.create", {{"type", "line"},
                                    {"name", "Styled"},
                                    {"refs", {{890, 900}, {910, 900}}}});
        core.run("feature.create", {{"type", "point"},
                                    {"name", "Mark"},
                                    {"params", {900, 906}}});
        QTableWidget &table = window.params();
        auto rowOf = [&table](const QString &key) {
            for (int r = 0; r < table.rowCount(); ++r)
                if (table.item(r, 0) && table.item(r, 0)->text() == key)
                    return r;
            return -1;
        };
        auto attrs = [&]() {
            const Shape *s = shapeNamed("Styled");
            return s ? s->data.value("attributes", json::array())
                     : json::array();
        };
        core.setSelection({idOf("Styled")});
        auto *add = table.findChild<QToolButton *>("addAttribute");
        // The dialog, filled in as a user would; a taken name first.
        QString refused;
        int shown = 0;
        window.params().attributeDialogShown = [&](QDialog &d) {
            QTimer::singleShot(0, &d, [&] {
                ++shown;
                auto *name = d.findChild<QLineEdit *>("attributeName");
                auto *type = d.findChild<QComboBox *>("attributeType");
                auto *ok = d.findChild<QDialogButtonBox *>()->button(
                    QDialogButtonBox::Ok);
                type->setCurrentIndex(type->findData("length"));
                d.findChild<QLineEdit *>("attributeValue")->setText("1.5 cm");
                if (shown == 2) { // depth is taken now
                    name->setText("depth");
                    ok->click();
                    refused =
                        d.findChild<QLabel *>("attributeError")->text();
                    d.reject();
                    return;
                }
                name->setText("depth");
                ok->click();
            });
        };
        check("attributes: an Add button", add != nullptr);
        if (add)
            add->click();
        check("attributes: added from the dialog, a length typed in cm",
              attrs().size() == 1 && attrs()[0]["name"] == "depth" &&
                  std::abs(attrs()[0]["value"].get<double>() - 15) < 1e-9,
              QString::fromStdString(attrs().dump()));
        add = table.findChild<QToolButton *>("addAttribute");
        if (add)
            add->click();
        check("attributes: a taken name refused, the dialog says why",
              shown == 2 && !refused.isEmpty() && attrs().size() == 1,
              refused);
        window.params().attributeDialogShown = nullptr;
        int r = rowOf("depth");
        check("attributes: in the editor with the drawing's unit",
              r >= 0 && table.item(r, 1)->text() == "15 mm",
              r >= 0 ? table.item(r, 1)->text() : QString());
        if (r >= 0)
            table.item(r, 1)->setText("2 cm");
        check("attributes: a value edited",
              std::abs(attrs()[0]["value"].get<double>() - 20) < 1e-9);
        r = rowOf("depth");
        if (r >= 0)
            table.item(r, 0)->setText("thickness");
        check("attributes: renamed in place",
              attrs()[0]["name"] == "thickness");
        core.run("attribute.set", {{"id", idOf("Styled")},
                                   {"name", "bought"},
                                   {"type", "boolean"},
                                   {"value", true}});
        r = rowOf("bought");
        if (r >= 0)
            table.item(r, 1)->setCheckState(Qt::Unchecked);
        check("attributes: a yes/no is a check box",
              attrs().size() == 2 && attrs()[1]["value"] == false);
        r = rowOf("thickness");
        auto *remove = table.findChild<QToolButton *>("removeAttribute");
        table.setCurrentCell(r, 1);
        const bool enabled = remove && remove->isEnabled();
        remove = table.findChild<QToolButton *>("removeAttribute");
        if (remove)
            remove->click();
        check("attributes: the current one removed",
              enabled && attrs().size() == 1 &&
                  attrs()[0]["name"] == "bought");

        // @impl 0f87-6b1c-26e7-1d6e
        // In the tree, closed at first; opened, it stays so.
        auto item = [&](const char *name) -> QTreeWidgetItem * {
            for (QTreeWidgetItem *i : treeItems(tree))
                if (i->text(0) == name)
                    return i;
            return nullptr;
        };
        QTreeWidgetItem *styled = item("Styled");
        check("tree: a feature's attributes under it, closed",
              styled && styled->childCount() == 1 &&
                  styled->child(0)->text(0) == "bought: no" &&
                  !styled->isExpanded() && !item("Mark")->childCount());
        if (styled)
            styled->setExpanded(true);
        core.run("attribute.set", {{"id", idOf("Styled")},
                                   {"name", "count"},
                                   {"type", "integer"},
                                   {"value", 3}});
        styled = item("Styled");
        check("tree: opened, it stays open as the drawing changes",
              styled && styled->isExpanded() &&
                  styled->childCount() == 2 &&
                  styled->child(1)->text(0) == "count: 3");

        // @impl 0f87-6b1c-26e7-7408
        // The graphics rows: a pattern from a list, a width typed.
        core.setSelection({idOf("Styled")});
        auto *line = table.findChild<QComboBox *>("lineBox");
        check("graphics: a line's rows",
              line && table.findChild<QToolButton *>("colorButton") &&
                  rowOf("width") >= 0 && rowOf("point") < 0);
        if (line)
            emit line->activated(line->findData("dash-dot"));
        r = rowOf("width");
        if (r >= 0)
            table.item(r, 1)->setText("4");
        const json style = shapeNamed("Styled")->data.value("style",
                                                             json());
        check("graphics: pattern and width set",
              style.value("line", "") == "dash-dot" &&
                  style.value("width", 0.0) == 4.0,
              QString::fromStdString(style.dump()));
        core.run("feature.style", {{"ids", {idOf("Styled")}},
                                   {"style", {{"color", "#00a000"}}}});
        // A point: its symbol and size.
        core.setSelection({idOf("Mark")});
        auto *point = table.findChild<QComboBox *>("pointBox");
        check("graphics: a point's rows",
              point && rowOf("size") >= 0 && rowOf("line") < 0);
        if (point)
            emit point->activated(point->findData("big-dot"));
        r = rowOf("size");
        if (r >= 0)
            table.item(r, 1)->setText("12");
        core.setSelection({});
        // Drawn so: green along the line; the big dot filled where a
        // cross would leave a gap.
        QImage img = v.grab().toImage();
        bool green = false;
        QPointF on = port.toScreen({896, 900});
        for (int dy = -2; dy <= 2; ++dy) {
            QColor c = img.pixelColor(int(on.x()), int(on.y()) + dy);
            green = green || (c.green() > 120 && c.red() < 80 &&
                              c.blue() < 80);
        }
        check("graphics: the line drawn in its color", green);
        QPointF m = port.toScreen({900, 906}) + QPointF(4, 0);
        QColor dot = img.pixelColor(int(m.x()), int(m.y()));
        check("graphics: the point drawn as a big dot",
              dot != img.pixelColor(int(m.x()) + 20, int(m.y())),
              dot.name());
        // Several at once: the graphics only, set on all.
        core.setSelection({idOf("Styled"), idOf("Mark")});
        r = rowOf("width");
        check("graphics: several features, their shared rows",
              r >= 0 && rowOf("name") < 0 && rowOf("Attributes") < 0 &&
                  table.findChild<QComboBox *>("lineBox") &&
                  table.findChild<QComboBox *>("pointBox"));
        if (r >= 0)
            table.item(r, 1)->setText("3");
        check("graphics: set on each",
              shapeNamed("Styled")->graphics.width == 3 &&
                  shapeNamed("Mark")->graphics.width == 3);
        // Copied and pasted: attributes and graphics follow.
        core.run("edit.copy", {{"ids", {idOf("Styled")}}});
        auto pasted = core.run("edit.paste", {{"offset", {0, 10}}});
        const Shape *copy = nullptr;
        if (pasted)
            for (const json &c : (*pasted)["created"])
                if (c.value("type", "") == "line")
                    copy = core.shape(c["id"]);
        check("copy and paste: attributes and graphics follow",
              copy &&
                  copy->data.value("attributes", json()) ==
                      shapeNamed("Styled")->data["attributes"] &&
                  copy->graphics.color == QColor("#00a000") &&
                  copy->graphics.line == "dash-dot");
        core.setSelection({});
    }
}

// Symbols: a point drawn as one, a marker annotation.
void SelfTest::symbols()
{
    // @impl 0f87-6b1c-3f2d-be22
    {
        port.set({{950, 900}, 10}, false);
        core.run("feature.create", {{"type", "point"},
                                    {"name", "Valve"},
                                    {"params", {950, 900}}});
        QTableWidget &table = window.params();
        auto rowOf = [&table](const QString &key) {
            for (int r = 0; r < table.rowCount(); ++r)
                if (table.item(r, 0) && table.item(r, 0)->text() == key)
                    return r;
            return -1;
        };
        auto style = [&]() {
            const Shape *s = shapeNamed("Valve");
            return s ? s->data.value("style", json::object())
                     : json::object();
        };
        // The chooser, as a user works it: a search, then a pick; or
        // a library added from a folder, then removed.
        QString chooserNote, libraryPath;
        int libraries = 0;
        std::string pick = "socket";
        window.params().symbolChooserShown = [&](QDialog &d) {
            QTimer::singleShot(0, &d, [&] {
                auto *search = d.findChild<QLineEdit *>("symbolSearch");
                auto *list = d.findChild<QListWidget *>("symbolList");
                auto *library = d.findChild<QComboBox *>("symbolLibrary");
                if (pick == "add") {
                    d.setProperty("libraryPath", libraryPath);
                    d.findChild<QPushButton *>("addLibrary")->click();
                    chooserNote = d.findChild<QLabel *>("symbolNote")->text();
                    libraries = library->count();
                    search->setText("Hydrant");
                } else if (pick == "remove") {
                    library->setCurrentIndex(library->findData("symlib"));
                    d.findChild<QPushButton *>("removeLibrary")->click();
                    libraries = library->count();
                    d.reject();
                    return;
                } else {
                    search->setText(QString::fromStdString(pick));
                }
                if (list->count() > 0)
                    list->setCurrentRow(0);
                d.findChild<QDialogButtonBox *>()
                    ->button(QDialogButtonBox::Ok)
                    ->click();
            });
        };
        core.setSelection({idOf("Valve")});
        auto *point = table.findChild<QComboBox *>("pointBox");
        int svg = point ? point->findData("svg") : -1;
        check("symbols: the point list offers a symbol", svg >= 0);
        pick = "Socket outlet with earth";
        if (point)
            emit point->activated(svg);
        check("symbols: chosen, the point is drawn as it",
              style().value("point", "") == "svg" &&
                  style().value("marker", "") ==
                      "draftpad/electrical/socket-outlet-earth",
              QString::fromStdString(style().dump()));
        auto *marker = table.findChild<QToolButton *>("markerButton");
        check("symbols: the marker's row shows its title",
              marker && marker->text() == "Socket outlet with earth");
        // The annotation: checked, a symbol chosen; its settings.
        pick = "gate valve";
        int r = rowOf("annotation");
        if (r >= 0)
            table.item(r, 1)->setCheckState(Qt::Checked);
        json a = style().value("annotation", json());
        check("symbols: an annotation added with its symbol",
              a.is_object() &&
                  a.value("symbol", "") == "draftpad/plumbing/gate-valve" &&
                  a.value("unit", "") == "px",
              QString::fromStdString(a.dump()));
        r = rowOf("offset x");
        if (r >= 0)
            table.item(r, 1)->setText("30");
        r = rowOf("leader");
        if (r >= 0)
            table.item(r, 1)->setCheckState(Qt::Checked);
        if (auto *unit = table.findChild<QComboBox *>("annotationUnitBox"))
            emit unit->activated(1);
        r = rowOf("symbol size");
        if (r >= 0)
            table.item(r, 1)->setText("8");
        a = style().value("annotation", json());
        check("symbols: offset, leader, unit and size set",
              a.value("offset", json()) == json({30, 16}) &&
                  a.value("leader", false) &&
                  a.value("unit", "") == "drawing" &&
                  a.value("size", 0.0) == 8.0,
              QString::fromStdString(a.dump()));
        // Drawn: ink where the symbol goes, 30 units right and 16 up.
        core.setSelection({});
        QImage img = v.grab().toImage();
        auto inked = [&](QPointF c, int half) {
            int n = 0;
            for (int y = -half; y <= half; ++y)
                for (int x = -half; x <= half; ++x)
                    n += img.pixelColor(int(c.x()) + x, int(c.y()) + y)
                             .lightness() < 120;
            return n;
        };
        check("symbols: the annotation drawn at its offset",
              inked(port.toScreen({980, 916}), 30) > 20 &&
                  inked(port.toScreen({950, 900}), 14) > 10);
        // A library of one's own: added in the chooser, kept in the
        // settings, its symbol chosen; then removed.
        QTemporaryDir temp;
        const QString lib = QDir(temp.path()).filePath("symlib");
        QDir().mkpath(lib + "/fire");
        {
            QFile f(lib + "/fire/hydrant.svg");
            if (f.open(QIODevice::WriteOnly))
                f.write("<svg viewBox=\"0 0 10 10\"><title>Hydrant</title>"
                        "<circle cx=\"5\" cy=\"5\" r=\"4\"/></svg>");
        }
        core.setSelection({idOf("Valve")});
        libraryPath = lib;
        pick = "add";
        if (auto *b = table.findChild<QToolButton *>("annotationButton"))
            b->click();
        check("symbols: a library added from the chooser",
              chooserNote.contains("1 symbol") && libraries == 3 &&
                  QSettings()
                      .value("symbols/libraries")
                      .toStringList()
                      .contains(lib),
              chooserNote);
        check("symbols: its symbol chosen",
              style()["annotation"].value("symbol", "") ==
                  "symlib/fire/hydrant");
        pick = "remove";
        if (auto *b = table.findChild<QToolButton *>("annotationButton"))
            b->click();
        check("symbols: the library removed, the drawing keeps its copy",
              libraries == 2 &&
                  QSettings().value("symbols/libraries").toStringList()
                      .isEmpty() &&
                  core.session().document().symbols().count(
                      "symlib/fire/hydrant"));
        window.params().symbolChooserShown = nullptr;
        // Unchecked, the annotation goes.
        r = rowOf("annotation");
        if (r >= 0)
            table.item(r, 1)->setCheckState(Qt::Unchecked);
        check("symbols: the annotation unchecked, gone",
              !style().contains("annotation") &&
                  style().value("point", "") == "svg");
        core.setSelection({});
    }
}

// Values: an annotation's is not edited, a blocked one refused.
void SelfTest::values()
{
    {
        core.run("document.new", {{"unit", "mm"}});
        auto make = [&](json p) {
            auto r = core.run("feature.create", p);
            return r ? r->value("id", std::string()) : std::string();
        };
        auto row = [&](const char *name) -> QTableWidgetItem * {
            for (int r = 0; r < params.rowCount(); ++r)
                if (params.item(r, 0)->text() == name)
                    return params.item(r, 1);
            return nullptr;
        };
        auto measure = [&](const std::string &id) {
            const Shape *s = core.shape(id);
            return s ? s->data.value("measure", -1.0) : -1.0;
        };
        std::string line =
            make({{"type", "line"}, {"refs", {{0, 0}, {40, 0}}}});
        std::string note = make({{"type", "length"},
                                 {"refs", {line}},
                                 {"props", {{"constraint", false}}}});
        core.setSelection({note});
        check("annotation: its value is not edited",
              !row("value") && row("measure") &&
                  !(row("measure")->flags() & Qt::ItemIsEditable));
        // The geometry moves on; made a constraint, it stays there.
        core.run("feature.delete", {{"ids", {note}}});
        std::string length =
            make({{"type", "length"}, {"name", "Len"}, {"refs", {line}}});
        note = make({{"type", "length"},
                     {"refs", {line}},
                     {"props", {{"constraint", false}}}});
        core.setSelection({length});
        row("value")->setText("60");
        check("a constraint's value: edited",
              std::abs(measure(length) - 60) < 1e-6 &&
                  std::abs(measure(note) - 60) < 1e-6);
        core.run("feature.delete", {{"ids", {length}}});
        core.setSelection({note});
        row("constraint")->setCheckState(Qt::Checked);
        check("annotation made a constraint: from its measure",
              std::abs(measure(note) - 60) < 1e-6 && row("value") &&
                  std::abs(row("value")->text().toDouble() - 60) < 1e-6);
        // A second length on the same line blocks the first.
        std::string other =
            make({{"type", "length"}, {"name", "Other"}, {"refs", {line}}});
        core.setSelection({other});
        row("value")->setText("70");
        check("a blocked value: refused, its blocker named",
              row("value") && row("value")->text() == "60" &&
                  window.statusFeedback().text().contains(
                      core.shape(note)->label()),
              window.statusFeedback().text().toStdString().c_str());
        // Nothing is left unsatisfied: the drawing still follows.
        std::string free =
            make({{"type", "line"}, {"refs", {{0, 20}, {30, 20}}}});
        std::string last = make({{"type", "length"}, {"refs", {free}}});
        core.setSelection({last});
        row("value")->setText("35");
        check("after a refused value, others still apply",
              std::abs(measure(last) - 35) < 1e-6);
    }
}

// Editing in the cells: a change rebuilds the table.
void SelfTest::cellEditing()
{
    // Focus, which ends an edit, needs a window really shown: only where
    // that shows nothing to the user.
    if (QGuiApplication::platformName() == "offscreen") {
        window.hide();
        window.setAttribute(Qt::WA_DontShowOnScreen, false);
        window.show();
        window.activateWindow();
        QApplication::processEvents();
        static QStringList warnings;
        static QtMessageHandler previous;
        warnings.clear();
        previous = qInstallMessageHandler(
            [](QtMsgType t, const QMessageLogContext &c, const QString &m) {
                if (m.contains("QAbstractItemView"))
                    warnings << m;
                previous(t, c, m);
            });
        for (const char *how :
             {"return", "tab", "click", "refused", "outside"}) {
            core.run("document.new", {{"unit", "mm"}});
            auto line = core.run("feature.create",
                                 {{"type", "line"},
                                  {"refs", {{0, 0}, {40, 0}}}});
            json length = {{"type", "length"}, {"refs", {(*line)["id"]}}};
            auto made = core.run("feature.create", length);
            const std::string id = (*made)["id"];
            const bool refused = std::string(how) == "refused";
            const bool outside = std::string(how) == "outside";
            if (refused)
                core.run("feature.create", length);
            core.setSelection({id});
            QTableWidgetItem *value = nullptr;
            for (int r = 0; r < params.rowCount(); ++r)
                if (params.item(r, 0)->text() == "value")
                    value = params.item(r, 1);
            params.setFocus();
            params.setCurrentItem(value);
            params.editItem(value);
            QApplication::processEvents();
            auto *editor = params.viewport()->findChild<QLineEdit *>();
            check("cell editor: opens", editor && editor->hasFocus(), how);
            if (!editor)
                continue;
            editor->setText("55");
            auto key = [&](int k) {
                QKeyEvent down(QEvent::KeyPress, k, Qt::NoModifier);
                QApplication::sendEvent(editor, &down);
            };
            if (std::string(how) == "tab")
                key(Qt::Key_Tab);
            else if (std::string(how) == "click")
                v.setFocus();
            else if (outside) // a script changes the drawing meanwhile
                core.run("feature.create",
                         {{"type", "point"}, {"params", {5, 5}}});
            else
                key(Qt::Key_Return);
            for (int i = 0; i < 5; ++i) {
                QApplication::processEvents();
                QApplication::sendPostedEvents(nullptr,
                                               QEvent::DeferredDelete);
            }
            const Shape *s = core.shape(id);
            QString shown;
            for (int r = 0; r < params.rowCount(); ++r)
                if (params.item(r, 0)->text() == "value")
                    shown = params.item(r, 1)->text();
            const double want = refused || outside ? 40 : 55;
            check("cell editor: the value typed is taken, and shown",
                  s && std::abs(s->data.value("measure", 0.0) - want) < 1e-6 &&
                      std::abs(shown.toDouble() - want) < 1e-6,
                  how);
            check("cell editor: the table rebuilt after the edit",
                  warnings.isEmpty(), how);
            warnings.clear();
        }
        // The same for the name of a layer.
        auto *tabs = window.findChild<QTabWidget *>();
        for (QWidget *w = &window.layers(); w; w = w->parentWidget())
            if (auto *t = qobject_cast<QTabWidget *>(w))
                tabs = t;
        const int page = tabs ? tabs->currentIndex() : 0;
        for (int i = 0; tabs && i < tabs->count(); ++i)
            if (tabs->widget(i)->isAncestorOf(&window.layers()))
                tabs->setCurrentIndex(i);
        QTreeWidget &layers = window.layers();
        layers.setFocus();
        layers.setCurrentItem(layers.topLevelItem(0), 1);
        layers.editItem(layers.topLevelItem(0), 1);
        QApplication::processEvents();
        auto *name = layers.viewport()->findChild<QLineEdit *>();
        check("layer name editor: opens", name && name->hasFocus());
        if (name) {
            name->setText("Walls");
            QKeyEvent down(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
            QApplication::sendEvent(name, &down);
            for (int i = 0; i < 5; ++i) {
                QApplication::processEvents();
                QApplication::sendPostedEvents(nullptr,
                                               QEvent::DeferredDelete);
            }
            check("layer name editor: the list rebuilt after the edit",
                  layers.topLevelItem(0)->text(1) == "Walls" &&
                      core.activeTab().layers.front().name == "Walls" &&
                      warnings.isEmpty());
        }
        if (tabs)
            tabs->setCurrentIndex(page);
        qInstallMessageHandler(previous);
        window.hide();
        window.setAttribute(Qt::WA_DontShowOnScreen);
        window.show();
    }
}

// Distance between two lines.
void SelfTest::lineDistance()
{
    for (const char *tool : {"tool:distance", "tool:distanceNote"})
        for (bool crossing : {false, true}) {
            core.run("document.new", {{"unit", "mm"}});
            auto line = [&](json refs) {
                core.run("feature.create",
                         {{"type", "line"}, {"refs", refs}});
            };
            line({{0, 0}, {40, 0}});
            line({{0, 20}, {40, crossing ? 35 : 20}});
            port.set({{0, 10}, 6}, false);
            window.toolAction(tool)->trigger();
            click(&v, port.toScreen({13, 0}));
            click(&v, port.toScreen({13, crossing ? 24.875 : 20}));
            click(&v, port.toScreen({-20, 10}));
            const Shape *made = newest("distance");
            bool constraint = std::string(tool) == "tool:distance";
            check(crossing ? "distance of two crossing lines: zero"
                           : "distance of two parallel lines: their gap",
                  made && made->data["refs"].size() == 2 &&
                      made->role == (constraint ? "constraint"
                                                : "annotation") &&
                      std::abs(made->data.value("measure", -1.0) -
                               (crossing ? 0 : 20)) < 1e-9,
                  tool);
            if (!made)
                continue;
            // Its note is picked where it is drawn: beside its leader.
            const std::string id = made->id;
            v.grab();
            click(&v, port.toScreen({-20, 10}) +
                          (crossing ? QPointF() : QPointF(-9, 0)));
            check("distance of two lines: its note",
                  core.selection() == std::vector<std::string>{id}, tool);
        }
}
