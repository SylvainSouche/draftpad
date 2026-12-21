#include "SelfTest.h"
#include "DeletionPanel.h"
#include "GpuSurface.h"
#include "Settings.h"
#include "Symbols.h"

#include "Core.h"
#include "Icons.h"
#include "MainWindow.h"
#include "Palette.h"
#include "Plane.h"
#include "Styles.h"
#include "Walls.h"

#include <dp/Session.h>
#include <dp/Symbol.h>

#include <QAction>
#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QContextMenuEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPageSize>
#include <QPrinter>
#include <QRegularExpression>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QToolBar>
#include <QTreeWidget>
#include <QComboBox>
#include <QColorDialog>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QSettings>
#include <QListWidget>
#include <QLineEdit>
#include <QPushButton>
#include <QToolButton>
#include <QTabBar>
#include <QTabWidget>
#include <QTimer>
#include <QTreeWidgetItemIterator>
#include <QWheelEvent>

#include <algorithm>
#include <clocale>
#include <cmath>
#include <cstdio>

#ifndef _WIN32
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif
#include <functional>

using json = nlohmann::json;

namespace {

int failures = 0;

/// The feature rows of the tree, in order, without its folders.
std::vector<QTreeWidgetItem *> treeItems(QTreeWidget &tree)
{
    std::vector<QTreeWidgetItem *> v;
    for (QTreeWidgetItemIterator it(&tree); *it; ++it)
        if ((*it)->data(0, Qt::UserRole + 2).toString().isEmpty())
            v.push_back(*it);
    return v;
}

void check(const char *name, bool ok, const QString &why = QString())
{
    std::printf("%s %s%s\n", ok ? "PASS" : "FAIL", name,
                ok || why.isEmpty() ? "" : qPrintable(": " + why));
    std::fflush(stdout);
    failures += ok ? 0 : 1;
}

void mouse(QWidget *w, QEvent::Type type, QPointF at, Qt::MouseButton b,
           Qt::MouseButtons held, Qt::KeyboardModifiers mods = {})
{
    QMouseEvent e(type, at, w->mapToGlobal(at), b, held, mods);
    QApplication::sendEvent(w, &e);
}

/// A click of the left button, as a user makes one.
void click(QWidget *w, QPointF at, Qt::KeyboardModifiers mods = {})
{
    mouse(w, QEvent::MouseMove, at, Qt::NoButton, Qt::NoButton, mods);
    mouse(w, QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton,
          mods);
    mouse(w, QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton,
          mods);
}

void key(QWidget *w, int k)
{
    QKeyEvent press(QEvent::KeyPress, k, Qt::NoModifier);
    QApplication::sendEvent(w, &press);
    QKeyEvent release(QEvent::KeyRelease, k, Qt::NoModifier);
    QApplication::sendEvent(w, &release);
}

int count(Core &core, const char *type, bool anonymous)
{
    int n = 0;
    for (const Shape &s : core.shapes())
        n += s.type == type && s.anonymous == anonymous;
    return n;
}

constexpr auto gap = plane::distance;

} // namespace

// @impl 0f87-6b19-a995-5566
int runSelfTest(MainWindow &window, Core &core)
{
    window.resize(1000, 700);
    QApplication::processEvents();
    Viewer &v = window.viewer();
    v.setView({{0, 0}, 10}, false); // 10 pixels per mm
    check("plugins", core.run("types.list").value_or(json()).dump().find(
                         "\"line\"") != std::string::npos);

    // Select is the command on at the start, in its own toolbar.
    QAction *selectCmd = window.toolAction(QString("select"));
    auto *selBar = window.findChild<QToolBar *>("selection");
    check("Select on by default",
          v.tool() == Viewer::Tool::Select && selectCmd->isChecked() &&
              selBar && selBar->actions().contains(selectCmd) &&
              !selectCmd->icon().isNull());
    window.toolAction(Viewer::Tool::Line)->trigger();
    bool off = !selectCmd->isChecked();
    key(&v, Qt::Key_Escape);
    check("Select back after Escape", off && selectCmd->isChecked() &&
                                          v.tool() == Viewer::Tool::Select);
    window.toolAction(Viewer::Tool::Circle)->trigger();
    selectCmd->trigger();
    check("Select ends a command", v.tool() == Viewer::Tool::Select &&
                                       selectCmd->isChecked());

    // A line from two clicks on empty space: two anonymous points.
    window.toolAction(Viewer::Tool::Line)->trigger();
    click(&v, v.toScreen({0, 0}));
    click(&v, v.toScreen({20, 10}));
    check("line from clicks", count(core, "line", false) == 1 &&
                                  count(core, "point", true) == 2);
    check("one-shot ends", v.tool() == Viewer::Tool::Select);

    // A click on an existing point reuses it.
    window.toolAction(Viewer::Tool::Line)->trigger();
    click(&v, v.toScreen({20, 10}) + QPointF(3, -2)); // within the snap
    click(&v, v.toScreen({20, -15}));
    check("snap reuses the point", count(core, "line", false) == 2 &&
                                       count(core, "point", true) == 3);

    // Shift quantizes through the core: 1 mm by default.
    window.toolAction(Viewer::Tool::Point)->trigger();
    click(&v, v.toScreen({-7.3, 4.6}), Qt::ShiftModifier);
    bool snapped = false;
    for (const Shape &s : core.shapes())
        if (s.type == "point" && gap(s.a, {-7, 5}) < 1e-9)
            snapped = true;
    check("shift snaps to the grid", snapped);

    // Undo goes through the core; it undoes the last change.
    int points = count(core, "point", false);
    window.findChild<QAction *>("undo")->trigger();
    check("undo", count(core, "point", false) == points - 1);
    core.run("edit.redo");

    // A circle: center, then a point on it.
    window.toolAction(Viewer::Tool::Circle)->trigger();
    click(&v, v.toScreen({40, 0}));
    click(&v, v.toScreen({45, 0}));
    bool circle = false;
    for (const Shape &s : core.shapes())
        if (s.kind == Shape::Kind::Circle && std::abs(s.radius - 5) < 1e-9)
            circle = true;
    check("circle", circle);

    // A double click on a toolbar button keeps the command on; Escape
    // ends it.
    auto *bar = window.findChild<QToolBar *>("features");
    QWidget *button = bar->widgetForAction(
        window.toolAction(Viewer::Tool::Point));
    QPointF mid(button->width() / 2.0, button->height() / 2.0);
    mouse(button, QEvent::MouseButtonPress, mid, Qt::LeftButton,
          Qt::LeftButton);
    mouse(button, QEvent::MouseButtonRelease, mid, Qt::LeftButton,
          Qt::NoButton);
    mouse(button, QEvent::MouseButtonDblClick, mid, Qt::LeftButton,
          Qt::LeftButton);
    mouse(button, QEvent::MouseButtonRelease, mid, Qt::LeftButton,
          Qt::NoButton);
    click(&v, v.toScreen({-30, -30}));
    click(&v, v.toScreen({-30, -40}));
    check("double click keeps it on",
          v.tool() == Viewer::Tool::Point && v.persistent());
    key(&v, Qt::Key_Escape);
    check("escape ends it", v.tool() == Viewer::Tool::Select);

    // Zooming keeps the point under the cursor in place.
    QPointF at(300, 200);
    QPointF before = v.toWorld(at);
    ViewState start = v.view();
    QWheelEvent wheel(at, v.mapToGlobal(at), QPoint(), QPoint(0, 240),
                      Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase,
                      false);
    QApplication::sendEvent(&v, &wheel);
    check("zoom keeps the cursor's point",
          v.view().scale > start.scale && gap(v.toWorld(at), before) < 1e-9);

    // Panning with the middle button moves the drawing with the mouse.
    QPointF w = v.toWorld({500, 300});
    mouse(&v, QEvent::MouseButtonPress, {500, 300}, Qt::MiddleButton,
          Qt::MiddleButton);
    mouse(&v, QEvent::MouseMove, {560, 340}, Qt::NoButton,
          Qt::MiddleButton);
    mouse(&v, QEvent::MouseButtonRelease, {560, 340}, Qt::MiddleButton,
          Qt::NoButton);
    check("pan", gap(v.toWorld({560, 340}), w) < 1e-9);

    // The view has its own history: pan, then zoom, are undone.
    v.undoView();
    v.undoView();
    check("view history", v.view() == start && v.canRedoView());
    int lines = count(core, "line", false);
    check("view undo leaves the drawing", lines == 2);

    // The tree lists named features only, in creation order.
    core.run("feature.create",
             {{"type", "point"}, {"name", "P"}, {"params", {1, 1}}});
    QTreeWidget &tree = window.tree();
    std::vector<QTreeWidgetItem *> rows = treeItems(tree);
    bool lastIsP = !rows.empty() && rows.back()->text(0) == "P";
    // The frame (Origin and the axes) first, then two lines, a circle,
    // four points; not the anonymous points; in the Default tab's
    // Default layer.
    check("tree", lastIsP && rows.size() == 3 + 7 &&
                      rows[0]->text(0) == "Origin" &&
                      tree.topLevelItemCount() == 3 + 1 &&
                      tree.topLevelItem(3)->child(0)->text(0) ==
                          "Default" &&
                      rows.back()->parent() ==
                          tree.topLevelItem(3)->child(0));
    tree.setCurrentItem(rows.back());
    check("tree selects", core.selection().size() == 1);
    check("parameter editor", window.params().rowCount() >= 2);

    // --- hover and selection ---
    v.setView({{0, 0}, 10}, false);
    auto shapeNamed = [&](const char *name) -> const Shape * {
        for (const Shape &s : core.shapes())
            if (s.name == name)
                return &s;
        return nullptr;
    };
    auto idOf = [&](const char *name) {
        const Shape *s = shapeNamed(name);
        return s ? s->id : std::string();
    };
    QLabel *hovered = nullptr;
    for (QLabel *l : window.findChildren<QLabel *>())
        if (l->text() == "Line1")
            hovered = l;
    mouse(&v, QEvent::MouseMove, v.toScreen({16, 8}) + QPointF(0, 3),
          Qt::NoButton, Qt::NoButton);
    for (QLabel *l : window.findChildren<QLabel *>())
        if (l->text() == "Line1")
            hovered = l;
    check("preselection named", hovered != nullptr);

    click(&v, v.toScreen({16, 8}) + QPointF(0, 3));
    check("select in the view",
          core.selection() == std::vector<std::string>{idOf("Line1")});
    bool startRow = false;
    for (int r = 0; r < window.params().rowCount(); ++r)
        startRow = startRow || (window.params().item(r, 0)->text() ==
                                    "start" &&
                                window.params().item(r, 1)->text() ==
                                    "0, 0");
    check("a line's fields", startRow);
    check("selection shows in the tree",
          tree.selectedItems().size() == 1 &&
              tree.selectedItems()[0]->text(0) == "Line1");
    click(&v, v.toScreen({40, 5}), Qt::ShiftModifier);
    check("shift adds to the selection", core.selection().size() == 2);
    // An empty place on the screen, clear of the rulers.
    click(&v, QPointF(v.width() - 40, v.height() - 40));
    check("a click on nothing clears it", core.selection().empty());
    tree.clearSelection();
    for (QTreeWidgetItem *i : treeItems(tree))
        if (i->text(0) == "Circle1")
            i->setSelected(true);
    check("select in the tree",
          core.selection() == std::vector<std::string>{idOf("Circle1")});

    // The parameter editor edits: the radius, as typed, and the name.
    QTableWidget &params = window.params();
    for (int r = 0; r < params.rowCount(); ++r)
        if (params.item(r, 0)->text() == "r")
            params.item(r, 1)->setText("7");
    check("edit a parameter", shapeNamed("Circle1") &&
                                  std::abs(shapeNamed("Circle1")->radius -
                                           7) < 1e-9);
    for (int r = 0; r < params.rowCount(); ++r)
        if (params.item(r, 0)->text() == "name")
            params.item(r, 1)->setText("Wheel");
    check("rename", shapeNamed("Wheel") != nullptr);
    for (int r = 0; r < params.rowCount(); ++r)
        if (params.item(r, 0)->text() == "r")
            params.item(r, 1)->setText("nonsense");
    check("a bad value is refused",
          std::abs(shapeNamed("Wheel")->radius - 7) < 1e-9);

    // Zoom on the selection centers it.
    v.zoomOnSelection();
    check("zoom on selection", gap(v.view().center, {40, 0}) < 1e-9);
    v.setView({{0, 0}, 10}, false);

    // The point command at a crossing: a point kept at the crossing.
    core.run("feature.create", {{"type", "line"}, {"name", "L3"},
                                {"refs", {{6, -5}, {6, 20}}}});
    core.setSelection({});
    window.toolAction(Viewer::Tool::Point)->trigger();
    click(&v, v.toScreen({6, 3}) + QPointF(3, 2));
    const Shape *x = nullptr;
    for (const Shape &s : core.shapes())
        if (s.type == "point" && !s.anonymous && gap(s.a, {6, 3}) < 1e-9)
            x = &s;
    check("point at a crossing",
          x && x->data.value("anchors", json::array()).size() == 2);
    // On a circle: a point that stays on it.
    window.toolAction(Viewer::Tool::Point)->trigger();
    click(&v, v.toScreen({40, 7}) + QPointF(2, 0));
    std::string onCircle;
    for (const Shape &s : core.shapes()) // the newest named point
        if (s.type == "point" && !s.anonymous)
            onCircle = s.id;
    core.run("feature.set", {{"id", idOf("Wheel")}, {"params", {{"r", 9}}}});
    const Shape *oc = core.shape(onCircle);
    check("point on a circle stays on it",
          oc && std::abs(gap(oc->a, {40, 0}) - 9) < 1e-6);

    // A command takes the selected points: two make a line at once.
    std::size_t linesBefore = 0;
    for (const Shape &s : core.shapes())
        linesBefore += s.type == "line";
    core.setSelection({idOf("Point2"), idOf("Point3")});
    window.toolAction(Viewer::Tool::Line)->trigger();
    std::size_t linesAfter = 0;
    for (const Shape &s : core.shapes())
        linesAfter += s.type == "line";
    check("a command consumes the selection",
          linesAfter == linesBefore + 1 && core.selection().empty() &&
              v.tool() == Viewer::Tool::Select);

    // Copy and paste: the copy comes selected.
    core.setSelection({idOf("Wheel")});
    window.findChild<QAction *>("copy")->trigger();
    std::size_t shapes = core.shapes().size();
    window.findChild<QAction *>("paste")->trigger();
    bool pastedCircle = false;
    for (const std::string &id : core.selection())
        if (const Shape *s = core.shape(id))
            pastedCircle = pastedCircle || (s->type == "circle" &&
                                            id != idOf("Wheel"));
    check("copy and paste", core.shapes().size() > shapes && pastedCircle,
          QString("%1 -> %2 shapes, %3 selected")
              .arg(shapes)
              .arg(core.shapes().size())
              .arg(core.selection().size()));
    // --- constraints and annotations ---
    v.setView({{115, 10}, 10}, false);
    core.setSelection({});
    window.toolAction(Viewer::Tool::Line)->trigger();
    click(&v, v.toScreen({100, 0}));
    click(&v, v.toScreen({130, 6}));
    std::string q1;
    for (const Shape &s : core.shapes())
        if (s.type == "line")
            q1 = s.id; // the newest line
    auto count = [&](const char *type) {
        int n = 0;
        for (const Shape &s : core.shapes())
            n += s.type == type;
        return n;
    };
    auto newest = [&](const char *type) -> const Shape * {
        const Shape *found = nullptr;
        for (const Shape &s : core.shapes())
            if (s.type == type)
                found = &s;
        return found;
    };
    // Horizontal: one click on the line.
    window.toolAction("tool:horizontal")->trigger();
    click(&v, v.toScreen({115, 3}) + QPointF(0, 2));
    const Shape *line = core.shape(q1);
    check("constraint from a click",
          count("horizontal") == 1 && line &&
              std::abs(line->a.y() - line->b.y()) < 1e-9 &&
              v.tool() == Viewer::Tool::Select);
    // Distance: two points, then a click that places its leader.
    window.toolAction("tool:distance")->trigger();
    click(&v, v.toScreen(core.shape(q1)->a));
    click(&v, v.toScreen(core.shape(q1)->b));
    check("waits for the leader", count("distance") == 0 &&
                                      window.statusPrompt().text().contains(
                                          "where it goes"));
    // While it is placed, the dimension it would make follows the
    // mouse, in blue.
    mouse(&v, QEvent::MouseMove, v.toScreen({115.3, 20.4}), Qt::NoButton,
          Qt::NoButton);
    {
        QImage img = v.grab().toImage();
        QPointF at = v.toScreen({108, 20.4});
        bool blue = false;
        for (int dy = -2; dy <= 2; ++dy) {
            QColor c = img.pixelColor(int(at.x()), int(at.y()) + dy);
            blue = blue || (c.blue() > 150 && c.red() < 120);
        }
        check("leader preview", blue);
    }
    // Shift snaps the leader as it snaps a point.
    click(&v, v.toScreen({115.3, 20.4}), Qt::ShiftModifier);
    const Shape *dist = newest("distance");
    check("distance placed",
          dist && dist->data["props"].contains("leader") &&
              dist->data["props"].value("constraint", false));
    check("shift snaps the leader",
          dist && dist->data["props"]["leader"] == json({115.0, 20.0}));
    // Its value, typed in the parameter editor.
    core.setSelection({dist->id});
    for (int r = 0; r < params.rowCount(); ++r)
        if (params.item(r, 0)->text() == "value")
            params.item(r, 1)->setText("40");
    line = core.shape(q1);
    check("dimension value", line && std::abs(gap(line->a, line->b) - 40) <
                                         1e-6);
    std::string distId = core.shape(newest("distance")->id)->id;
    // A note is selected where it is drawn: on its label.
    core.setSelection({});
    v.update();
    v.grab(); // draws, so the labels are where they show
    line = core.shape(q1);
    double midX = (line->a.x() + line->b.x()) / 2;
    click(&v, v.toScreen({midX, 20}) + QPointF(0, -9));
    check("select a note in the view",
          core.selection() == std::vector<std::string>{distId});
    // Fixed start: the line is fully constrained.
    core.setSelection({});
    std::string hId = newest("horizontal")->id;
    bool greenBefore = !core.groupFull(hId) && !core.groupFull(distId);
    window.toolAction("tool:fixed")->trigger();
    click(&v, v.toScreen(core.shape(q1)->a));
    line = core.shape(q1);
    check("fully constrained",
          line && line->data.value("state", "") == "full");
    // The constraints linked together turn orange at 0 DOF, in the
    // view and in the tree; others stay green.
    auto treeIcon = [&](const std::string &id) {
        for (QTreeWidgetItem *i : treeItems(tree))
            if (i->data(0, Qt::UserRole).toString() ==
                QString::fromStdString(id))
                // Large enough for solid strokes at any pixel ratio.
                return i->icon(0).pixmap(48).toImage();
        return QImage();
    };
    auto hasColor = [](const QImage &img, int r, int g, int b) {
        for (int y = 0; y < img.height(); ++y)
            for (int x = 0; x < img.width(); ++x) {
                QColor c = img.pixelColor(x, y);
                if (c.alpha() > 200 && std::abs(c.red() - r) < 30 &&
                    std::abs(c.green() - g) < 30 && std::abs(c.blue() - b) < 30)
                    return true;
            }
        return false;
    };
    check("group at 0 DOF", greenBefore && core.groupFull(hId) &&
                                core.groupFull(distId));
    check("group at 0 DOF: orange",
          hasColor(treeIcon(hId), 0xe0, 0x8a, 0x00));
    // One too many: over-constrained, reported; undo takes it back.
    window.toolAction("tool:vertical")->trigger();
    click(&v, v.toScreen((line->a + line->b) / 2) + QPointF(0, 2));
    bool over = false;
    for (const Shape &s : core.shapes())
        over = over || core.overConstrained(s.id);
    check("over-constrained", over && window.statusFeedback().text()
                                          .startsWith("Over-constrained"));
    core.run("edit.undo");
    over = false;
    for (const Shape &s : core.shapes())
        over = over || core.overConstrained(s.id);
    check("undo clears it", !over && count("vertical") == 0);

    // The x-y annotation: on a point, placed by a last click; not a
    // constraint.
    core.run("feature.create", {{"type", "point"}, {"name", "Q"},
                                {"params", {110, -20}}});
    window.toolAction("tool:xy")->trigger();
    click(&v, v.toScreen({110, -20}));
    click(&v, v.toScreen({125, -25}));
    const Shape *xy = newest("fixed");
    check("x-y annotation", xy && xy->role == "annotation" &&
                                shapeNamed("Q")->data.value("state", "") !=
                                    "full");
    // The constraint flag turns it into a constraint, and back.
    std::string xyId = xy->id;
    core.setSelection({xyId});
    for (int r = 0; r < params.rowCount(); ++r)
        if (params.item(r, 0)->text() == "constraint")
            params.item(r, 1)->setCheckState(Qt::Checked);
    check("flag in the editor", core.shape(xyId)->role == "constraint" &&
                                    shapeNamed("Q")->data.value("state", "") ==
                                        "full");
    QMenu *menu = window.contextMenu(xyId);
    if (auto *flag = menu->findChild<QAction *>("constraint"))
        flag->setChecked(false);
    delete menu;
    check("flag in the context menu",
          core.shape(xyId)->role == "annotation");

    // A text, free on the canvas.
    v.askText = [] { return std::optional<QString>("hello"); };
    core.setSelection({});
    window.toolAction("tool:text")->trigger();
    click(&v, v.toScreen({100, 30}));
    const Shape *note = newest("text");
    check("text annotation",
          note && note->data["props"].value("text", "") == "hello");
    // Constraints are features of the tree.
    bool inTree = false;
    for (QTreeWidgetItem *i : treeItems(tree))
        inTree = inTree || i->data(0, Qt::UserRole + 1) == "distance";
    check("constraints in the tree", inTree);
    // @impl 0f87-6b1a-977c-1120
    // In a layer: the geometry, then a Constraints folder and an
    // Annotations folder, which are not selectable.
    {
        bool grouped = true, constraints = false, annotations = false;
        bool foldersLast = true;
        for (QTreeWidgetItemIterator it(&tree); *it; ++it) {
            QTreeWidgetItem *i = *it;
            const QString key = i->data(0, Qt::UserRole + 2).toString();
            const std::string id =
                i->data(0, Qt::UserRole).toString().toStdString();
            const Shape *s = core.shape(id);
            QTreeWidgetItem *up = i->parent();
            const QString upKey =
                up ? up->data(0, Qt::UserRole + 2).toString() : QString();
            if (s && (s->role == "constraint" || s->role == "annotation")) {
                const QString want = s->role == "constraint"
                                         ? "constraints:"
                                         : "annotations:";
                grouped = grouped && upKey.startsWith(want);
                (s->role == "constraint" ? constraints : annotations) = true;
            } else if (s && s->role == "geometry") {
                grouped = grouped && upKey.startsWith("layer:");
            }
            if (key.startsWith("layer:")) // its folders after its rows
                for (int k = 1; k < i->childCount(); ++k) {
                    bool before = !i->child(k - 1)
                                       ->data(0, Qt::UserRole + 2)
                                       .toString()
                                       .isEmpty();
                    bool after = i->child(k)
                                     ->data(0, Qt::UserRole + 2)
                                     .toString()
                                     .isEmpty();
                    foldersLast = foldersLast && !(before && after);
                }
            if (key.startsWith("constraints:") ||
                key.startsWith("annotations:"))
                grouped = grouped && !(i->flags() & Qt::ItemIsSelectable) &&
                          (key.startsWith("constraints:")
                               ? i->text(0) == "Constraints"
                               : i->text(0) == "Annotations");
        }
        check("tree: constraints and annotations in their folders",
              grouped && constraints && annotations && foldersLast);
    }

    // --- drag ---
    v.setView({{300, 300}, 10}, false);
    window.toolAction(Viewer::Tool::Line)->trigger(); // and back: Select
    key(&v, Qt::Key_Escape);
    core.setSelection({});
    core.run("feature.create", {{"type", "point"}, {"name", "D1"},
                                {"params", {300, 300}}});
    core.run("feature.create",
             {{"type", "line"}, {"name", "DL"}, {"refs", {"D1", {310, 300}}}});
    auto drag = [&](QPointF from, QPointF to) {
        mouse(&v, QEvent::MouseButtonPress, from, Qt::LeftButton,
              Qt::LeftButton);
        for (int i = 1; i <= 4; ++i)
            mouse(&v, QEvent::MouseMove, from + (to - from) * (i / 4.0),
                  Qt::NoButton, Qt::LeftButton);
        mouse(&v, QEvent::MouseButtonRelease, to, Qt::LeftButton,
              Qt::NoButton);
    };
    drag(v.toScreen({300, 300}), v.toScreen({302, 305}));
    const Shape *dl = shapeNamed("DL");
    check("drag a point, its line follows",
          dl && gap(dl->a, {302, 305}) < 1e-6 && gap(dl->b, {310, 300}) < 1e-6);
    core.run("edit.undo");
    dl = shapeNamed("DL");
    check("a drag is one undo step", dl && gap(dl->a, {300, 300}) < 1e-6);
    drag(v.toScreen({305, 300}), v.toScreen({305, 304}));
    dl = shapeNamed("DL");
    check("drag a line", dl && gap(dl->a, {300, 304}) < 1e-6 &&
                             gap(dl->b, {310, 304}) < 1e-6 &&
                             core.selection().empty());

    // --- box selection ---
    auto picked = [&](const char *name) {
        const Shape *sh = shapeNamed(name);
        return sh && core.selected(sh->id);
    };
    // To the right, what is wholly inside: the line and its ends.
    drag(v.toScreen({298, 302}), v.toScreen({312, 306}));
    check("window selection", picked("DL") && picked("D1"));
    // To the left, what it touches: the line, not its far end.
    drag(v.toScreen({306, 306}), v.toScreen({304, 302}));
    check("crossing selection", picked("DL") && !picked("D1") &&
                                    core.selection().size() == 1);
    // With shift, added to the selection.
    mouse(&v, QEvent::MouseButtonPress, v.toScreen({298, 302}),
          Qt::LeftButton, Qt::LeftButton);
    mouse(&v, QEvent::MouseMove, v.toScreen({301, 306}), Qt::NoButton,
          Qt::LeftButton, Qt::ShiftModifier);
    mouse(&v, QEvent::MouseButtonRelease, v.toScreen({301, 306}),
          Qt::LeftButton, Qt::NoButton, Qt::ShiftModifier);
    check("box adds with shift", picked("DL") && picked("D1"));
    core.setSelection({});

    // --- notes dragged ---
    core.run("feature.create", {{"type", "text"},
                                {"name", "Moved"},
                                {"props", {{"text", "drag me"},
                                           {"position", {300, 315}}}}});
    v.grab(); // the notes' places are found when drawn
    drag(v.toScreen({300, 315}), v.toScreen({304, 317}));
    const Shape *moved = shapeNamed("Moved");
    check("drag a text",
          moved && moved->data["props"]["position"] == json({304.0, 317.0}));
    core.run("edit.undo");
    moved = shapeNamed("Moved");
    check("a text drag is one undo step",
          moved && moved->data["props"]["position"] == json({300.0, 315.0}));
    core.run("feature.create", {{"type", "point"}, {"name", "D3"},
                                {"params", {310, 304}}});
    core.run("feature.create",
             {{"type", "distance"},
              {"name", "DD"},
              {"refs", {"D1", "D3"}},
              {"props", {{"constraint", false}, {"leader", {305, 296}}}}});
    const Shape *dd = shapeNamed("DD");
    if (dd) {
        // On the dimension's line, under its text.
        v.grab();
        drag(v.toScreen({305, 296}), v.toScreen({305, 294}));
        dd = shapeNamed("DD");
    }
    check("drag a leader",
          dd && dd->data["props"]["leader"] == json({305.0, 294.0}));

    // --- an input replaced from the parameter editor ---
    core.run("feature.create", {{"type", "point"}, {"name", "D4"},
                                {"params", {300, 310}}});
    core.setSelection({shapeNamed("DL")->id});
    int inputRow = -1;
    for (int r = 0; r < params.rowCount(); ++r)
        if (params.item(r, 0)->text() == "input 1")
            inputRow = r;
    check("inputs in the parameter editor",
          inputRow >= 0 && params.item(inputRow, 1)->text() == "D1");
    window.replaceInput(0);
    click(&v, v.toScreen({300, 310}));
    const Shape *dl4 = shapeNamed("DL");
    check("input replaced by a click",
          dl4 && gap(dl4->a, {300, 310}) < 1e-6 && !v.picker &&
              dl4->data["refs"][0] == json(shapeNamed("D4")->id));
    core.run("edit.undo");
    window.replaceInput(0);
    key(&v, Qt::Key_Escape);
    check("Escape gives up replacing", !v.picker);
    core.setSelection({});

    // --- rulers and the axis overlay ---
    auto guides = [&] { return count("guide"); };
    int g0 = guides();
    // From the top ruler: a horizontal guide where it is dropped; shift
    // snaps it.
    QPointF drop = v.toScreen({305.3, 296.4});
    drag(QPointF(drop.x(), 10), drop);
    const Shape *hg = newest("guide");
    check("guide from the top ruler",
          guides() == g0 + 1 && hg && !hg->vertical &&
              std::abs(hg->position - 296.4) < 0.2);
    mouse(&v, QEvent::MouseButtonPress, QPointF(10, drop.y()),
          Qt::LeftButton, Qt::LeftButton);
    mouse(&v, QEvent::MouseMove, drop, Qt::NoButton, Qt::LeftButton,
          Qt::ShiftModifier);
    mouse(&v, QEvent::MouseButtonRelease, drop, Qt::LeftButton,
          Qt::NoButton, Qt::ShiftModifier);
    const Shape *vg = newest("guide");
    check("guide from the left ruler, snapped",
          guides() == g0 + 2 && vg && vg->vertical &&
              std::abs(vg->position - 305) < 1e-9);
    drag(QPointF(drop.x(), 10), QPointF(drop.x() + 30, 12));
    check("dropped on the ruler: no guide", guides() == g0 + 2);
    // A guide is dragged across, as geometry is.
    std::string vgId = vg->id;
    drag(v.toScreen({305, 290}), v.toScreen({308, 291}));
    vg = core.shape(vgId);
    check("drag a guide", vg && std::abs(vg->position - 308) < 1e-6);
    core.run("edit.undo");
    // @impl 0f87-6b1a-7566-cd71
    // While it moves, its coordinate shows beside it; shift snaps it.
    {
        QPointF from = v.toScreen({305, 290});
        mouse(&v, QEvent::MouseButtonPress, from, Qt::LeftButton,
              Qt::LeftButton);
        mouse(&v, QEvent::MouseMove, v.toScreen({306.2, 290}),
              Qt::NoButton, Qt::LeftButton);
        QString free = v.guideValueText();
        mouse(&v, QEvent::MouseMove, v.toScreen({308.4, 291}),
              Qt::NoButton, Qt::LeftButton, Qt::ShiftModifier);
        QString snapped = v.guideValueText();
        mouse(&v, QEvent::MouseButtonRelease, v.toScreen({308.4, 291}),
              Qt::LeftButton, Qt::NoButton, Qt::ShiftModifier);
        vg = core.shape(vgId);
        check("guide coordinate shown while dragged",
              free.startsWith("x = 306.") && snapped.startsWith("x = 308") &&
                  snapped.endsWith(core.unit()),
              free + " / " + snapped);
        check("guide drag snaps with shift",
              vg && std::abs(vg->position - 308) < 1e-9 &&
                  v.guideValueText().isEmpty());
        core.run("edit.undo");
        mouse(&v, QEvent::MouseButtonPress, QPointF(drop.x(), 10),
              Qt::LeftButton, Qt::LeftButton);
        mouse(&v, QEvent::MouseMove, v.toScreen({305, 296.4}),
              Qt::NoButton, Qt::LeftButton);
        QString dropping = v.guideValueText();
        mouse(&v, QEvent::MouseMove, QPointF(drop.x(), 10), Qt::NoButton,
              Qt::LeftButton);
        mouse(&v, QEvent::MouseButtonRelease, QPointF(drop.x(), 10),
              Qt::LeftButton, Qt::NoButton);
        check("guide coordinate shown while dropped",
              dropping.startsWith("y = 296."), dropping);
    }
    // The overlay's x axis, taken by the angle tool.
    QPointF xAxis(Viewer::kRuler + 34 + 20, v.height() - 34);
    window.toolAction("tool:angle")->trigger();
    click(&v, xAxis);
    click(&v, v.toScreen({305, 304}));
    click(&v, v.toScreen({320, 310}));
    const Shape *ang = newest("angle");
    check("angle to the overlay's x axis",
          ang && ang->data["refs"][0] == json({{"frame", "x-axis"}}));
    {
        QImage img = v.grab().toImage();
        QColor axis = img.pixelColor(int(xAxis.x()), int(xAxis.y()));
        QColor ruler = img.pixelColor(int(v.width() / 2), 3);
        check("axis overlay and rulers drawn",
              axis.red() > 150 && axis.green() < 100 &&
                  ruler.red() > 200 && ruler.red() < 240);
    }

    // --- the frame: Origin and the axes, selectable ---
    v.setView({{0, 0}, 10}, false);
    core.setSelection({});
    int features = int(core.shapes().size());
    click(&v, v.toScreen({0, 0}));
    check("select the origin",
          core.selection() == std::vector<std::string>{"frame:origin"} &&
              params.rowCount() >= 1 && params.item(0, 1)->text() == "Origin");
    key(&v, Qt::Key_Delete);
    check("the origin is not deleted",
          int(core.shapes().size()) == features &&
              core.selection().size() == 1);
    // A command takes it as its first point.
    window.toolAction(Viewer::Tool::Line)->trigger();
    click(&v, v.toScreen({-12, -9}));
    const Shape *fromO = newest("line");
    check("a line from the selected origin",
          fromO && fromO->data["refs"][0] == json({{"frame", "origin"}}));
    // An axis, on the drawing's reference or on the overlay.
    click(&v, v.toScreen({0, 0}) + QPointF(25, 0));
    check("select the x axis",
          core.selection() == std::vector<std::string>{"frame:x-axis"});
    click(&v, QPointF(Viewer::kRuler + 34, v.height() - 34 - 20),
          Qt::ShiftModifier);
    check("and the y axis on the overlay", core.selection().size() == 2 &&
                                               core.selected("frame:y-axis"));
    core.setSelection({"frame:x-axis"});
    window.toolAction("tool:parallel")->trigger();
    click(&v, v.toScreen({-6, -4.5}));
    const Shape *par = newest("parallel");
    check("parallel to the selected axis",
          par && par->data["refs"][0] == json({{"frame", "x-axis"}}));
    core.run("edit.undo");
    // Collinear with the axis: the line's far end goes onto it.
    core.setSelection({"frame:x-axis"});
    window.toolAction("tool:collinear")->trigger();
    click(&v, v.toScreen({-6, -4.5}));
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
        v.setView({{0, 0}, 10}, false);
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
        window.toolAction(Viewer::Tool::Line)->trigger();
        click(&v, v.toScreen({0, 0}));
        click(&v, v.toScreen({10, 0}));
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
        mouse(&v, QEvent::MouseButtonPress, v.toScreen({5, 0}),
              Qt::LeftButton, Qt::LeftButton);
        for (int i = 1; i <= 4; ++i)
            mouse(&v, QEvent::MouseMove, v.toScreen({5, i * 1.0}),
                  Qt::NoButton, Qt::LeftButton);
        mouse(&v, QEvent::MouseButtonRelease, v.toScreen({5, 4}),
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
    v.setView({{0, 0}, 10}, false);
    QImage img = v.grab().toImage();
    QPointF o = v.toScreen({0, 0}) * img.devicePixelRatio();
    QColor c = img.pixelColor(int(o.x() + 20 * img.devicePixelRatio()),
                              int(o.y()));
    check("origin reference", c.red() > 150 && c.green() < 120);

    // --- tabs and layers ---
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
    click(&v, (v.toScreen(end1) + v.toScreen(line1 ? line1->a : end1)) / 2);
    check("another tab's geometry is not selected", core.selection().empty());
    window.toolAction(Viewer::Tool::Line)->trigger();
    click(&v, v.toScreen(end1));
    click(&v, v.toScreen(end1 + QPointF(7, 9)));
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

    // --- arcs, polylines and the geometric operations ---
    // @impl 0f87-6b19-fc44-7cc4
    core.run("document.new");
    v.setView({{35, -15}, 5}, false);
    auto spot = [&](double x, double y) { return v.toScreen({x, y}); };
    // An arc: center, start, end, counterclockwise.
    window.toolAction(Viewer::Tool::Arc)->trigger();
    // Its preview follows the mouse: the radius, then the arc.
    auto previewMoves = [&](QPointF from, QPointF to) {
        mouse(&v, QEvent::MouseMove, from, Qt::NoButton, Qt::NoButton);
        QImage before = v.grab().toImage();
        mouse(&v, QEvent::MouseMove, to, Qt::NoButton, Qt::NoButton);
        return v.grab().toImage() != before;
    };
    click(&v, spot(10, 10));
    bool radiusPreview = previewMoves(spot(18, 10), spot(18, 14));
    click(&v, spot(20, 10));
    bool arcPreview = previewMoves(spot(12, 22), spot(4, 20));
    click(&v, spot(10, 25));
    check("arc previews", radiusPreview && arcPreview);
    const Shape *arc = nullptr;
    for (const Shape &s : core.shapes())
        if (s.type == "arc")
            arc = &s;
    check("arc", arc && std::abs(arc->radius - 10) < 1e-6 &&
                     std::abs(arc->sweep - 90) < 1e-6);
    // A polyline: clicks, a double click on the last point.
    window.toolAction(Viewer::Tool::Polyline)->trigger();
    click(&v, spot(30, 0));
    click(&v, spot(40, 0));
    check("polyline preview", previewMoves(spot(42, 6), spot(38, 9)));
    click(&v, spot(40, 10));
    mouse(&v, QEvent::MouseButtonDblClick, spot(40, 10), Qt::LeftButton,
          Qt::LeftButton);
    mouse(&v, QEvent::MouseButtonRelease, spot(40, 10), Qt::LeftButton,
          Qt::NoButton);
    check("polyline", ::count(core, "line", false) == 2 &&
                          v.tool() == Viewer::Tool::Select);
    // A press dragged: the next element is an arc, tangent.
    window.toolAction(Viewer::Tool::Polyline)->trigger();
    click(&v, spot(60, 0));
    mouse(&v, QEvent::MouseButtonPress, spot(70, 0), Qt::LeftButton,
          Qt::LeftButton);
    mouse(&v, QEvent::MouseMove, spot(73, 2), Qt::NoButton, Qt::LeftButton);
    mouse(&v, QEvent::MouseButtonRelease, spot(73, 2), Qt::LeftButton,
          Qt::NoButton);
    check("polyline arc preview", previewMoves(spot(74, 4), spot(76, 6)));
    click(&v, spot(75, 5));
    key(&v, Qt::Key_Return);
    check("polyline arc", ::count(core, "arc", false) == 2 &&
                              ::count(core, "tangent", false) == 1);
    // @impl 0f87-6b1f-f7f9-6342
    // Ended by a right click: at the last point made, nothing added
    // where the right click is.
    auto newestLine = [&]() -> const Shape * {
        const Shape *found = nullptr;
        for (const Shape &sh : core.shapes())
            if (sh.type == "line")
                found = &sh;
        return found;
    };
    auto endsAt = [&](const Shape *l, QPointF p) {
        return l && (QLineF(l->a, p).length() < 1e-6 ||
                     QLineF(l->b, p).length() < 1e-6);
    };
    int polyLines = ::count(core, "line", false);
    window.toolAction(Viewer::Tool::Polyline)->trigger();
    click(&v, spot(80, 0));
    click(&v, spot(90, 0));
    click(&v, spot(90, 10));
    {
        QContextMenuEvent menu(QContextMenuEvent::Mouse,
                               spot(100, 30).toPoint(),
                               v.mapToGlobal(spot(100, 30).toPoint()));
        QApplication::sendEvent(&v, &menu);
    }
    check("polyline ended by a right click",
          ::count(core, "line", false) == polyLines + 2 &&
              endsAt(newestLine(), {90, 10}) &&
              !endsAt(newestLine(), {100, 30}));
    // Ended by a double click: its point is the last.
    polyLines = ::count(core, "line", false);
    window.toolAction(Viewer::Tool::Polyline)->trigger();
    click(&v, spot(80, -50));
    click(&v, spot(90, -50));
    click(&v, spot(95, -45));
    mouse(&v, QEvent::MouseButtonDblClick, spot(95, -45), Qt::LeftButton,
          Qt::LeftButton);
    mouse(&v, QEvent::MouseButtonRelease, spot(95, -45), Qt::LeftButton,
          Qt::NoButton);
    check("polyline ended by a double click",
          ::count(core, "line", false) == polyLines + 2 &&
              endsAt(newestLine(), {95, -45}));
    // Split: the line, where to cut it, Enter.
    core.run("feature.create", {{"type", "line"},
                                {"name", "S"},
                                {"refs", {{0, -20}, {20, -20}}}});
    window.toolAction(Viewer::Tool::Split)->trigger();
    click(&v, spot(5, -20));
    click(&v, spot(12, -20));
    key(&v, Qt::Key_Return);
    check("split", shapeNamed("S.1") && shapeNamed("S.2"));
    // Cut: the line, then the line across it.
    core.run("feature.create", {{"type", "line"},
                                {"name", "C"},
                                {"refs", {{0, -30}, {20, -30}}}});
    core.run("feature.create", {{"type", "line"},
                                {"name", "V"},
                                {"refs", {{10, -36}, {10, -24}}}});
    window.toolAction(Viewer::Tool::Cut)->trigger();
    click(&v, spot(3, -30));
    click(&v, spot(10, -34));
    check("cut", shapeNamed("C.1") && shapeNamed("C.2"));
    // Relimit: the line, the cutter, the part to keep.
    core.run("feature.create", {{"type", "line"},
                                {"name", "R"},
                                {"refs", {{0, -40}, {20, -40}}}});
    core.run("feature.create", {{"type", "line"},
                                {"name", "W"},
                                {"refs", {{15, -46}, {15, -38}}}});
    window.toolAction(Viewer::Tool::Relimit)->trigger();
    click(&v, spot(3, -40));
    click(&v, spot(15, -43));
    click(&v, spot(5, -40));
    const Shape *kept = shapeNamed("R.1");
    check("relimit", kept && !shapeNamed("R.2") &&
                         std::abs(std::max(kept->a.x(), kept->b.x()) - 15) <
                             1e-6);
    // Symmetry: what is selected, about a line; kept symmetric.
    core.setSelection({idOf("S.1")});
    window.findChild<QAction *>("keepSymmetric")->setChecked(true);
    window.toolAction(Viewer::Tool::Symmetry)->trigger();
    lines = ::count(core, "line", false);
    click(&v, spot(10, -27));
    check("symmetry", ::count(core, "line", false) == lines + 1 &&
                          ::count(core, "symmetric", false) >= 1);
    window.findChild<QAction *>("keepSymmetric")->setChecked(false);
    // Duplicate: moved right and down, selected.
    core.setSelection({idOf("C.1")});
    lines = ::count(core, "line", false);
    window.findChild<QAction *>("duplicate")->trigger();
    const Shape *copy = nullptr;
    for (const std::string &id : core.selection())
        if (const Shape *s = core.shape(id); s && s->type == "line")
            copy = s;
    check("duplicate", ::count(core, "line", false) == lines + 1 && copy &&
                           copy->a.x() > shapeNamed("C.1")->a.x() &&
                           copy->a.y() < shapeNamed("C.1")->a.y());

    // --- the deletion panel ---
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
    click(&v, v.toScreen({5, 10}));
    check("dependent resolved", panel && panel->okButton().isEnabled());
    if (panel)
        panel->okButton().click();
    const Shape *d = shapeNamed("D");
    check("reassigned", !shapeNamed("L") && d &&
                            d->data["refs"][1] == idOf("M") &&
                            !v.picker);
    // Cancel changes nothing.
    segment("N", {0, 20}, {10, 20});
    core.run("feature.create",
             {{"type", "distance"}, {"name", "E"}, {"refs", {"P", "N"}}});
    core.setSelection({idOf("N")});
    window.findChild<QAction *>("delete")->trigger();
    panel = panelNow();
    click(&v, v.toScreen({5, 10}));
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

    // --- scale and settings ---
    // @impl 0f87-6b1a-4b77-d8f3
    std::vector<ScaleChoice> metric = scalesFor("mm");
    std::vector<ScaleChoice> imperial = scalesFor("in");
    check("scales follow the unit",
          metric.size() > 8 && metric.back().label == "1:1000" &&
              std::any_of(imperial.begin(), imperial.end(),
                          [](const ScaleChoice &c) {
                              return c.label == "1/4\" = 1'";
                          }) &&
              scalesFor("m").back().label == "1:10000");
    window.scaleButton().menu()->aboutToShow();
    QAction *half = nullptr;
    for (QAction *a : window.scaleButton().menu()->actions())
        if (a->text() == "1:2")
            half = a;
    if (half)
        half->trigger();
    check("scale chosen", half && v.scaleText() == "1:2");
    // The units drop-up: the system, then the length units of it.
    // @impl 0f87-6b1a-6f21-b251
    auto unitAction = [&](const QString &text) -> QAction * {
        window.unitsButton().menu()->aboutToShow();
        for (QAction *a : window.unitsButton().menu()->actions())
            if (a->text() == text)
                return a;
        return nullptr;
    };
    const QString unitBefore = core.unit();
    QAction *cm = unitAction("cm");
    if (cm)
        cm->trigger();
    check("units: a metric unit", cm && core.unit() == "cm" &&
                                      window.unitsButton().text() ==
                                          "SI · cm");
    QAction *imperialSystem = unitAction("Imperial");
    if (imperialSystem)
        imperialSystem->trigger();
    check("units: imperial system", core.unit() == "in" &&
                                        unitAction("ft") &&
                                        !unitAction("mm"));
    QAction *metricSystem = unitAction("Metric (SI)");
    if (metricSystem)
        metricSystem->trigger();
    check("units: back to SI", core.unit() == "mm" && unitAction("km"));
    if (QAction *back = unitAction(unitBefore))
        back->trigger();
    {
        QToolButton &b = window.unitsButton();
        QMenu *m = b.menu();
        m->popup(b.mapToGlobal(QPoint(0, b.height())));
        QApplication::processEvents();
        // Asked below the button, it is shown above it. (Offscreen, a
        // popup closes at once: its place is what is checked.)
        bool up = m->geometry().bottom() < b.mapToGlobal(QPoint(0, 0)).y();
        m->hide();
        check("units menu opens upward", up);
    }
    ViewSettings saved = ViewSettings::current();
    ViewSettings::current().background = QColor(255, 255, 255);
    ViewSettings::current().grid = false;
    QImage plain = v.grab().toImage();
    check("background setting",
          plain.pixelColor(plain.width() / 3, plain.height() / 3) ==
              QColor(255, 255, 255));
    ViewSettings::current() = saved;
    // @impl 0f87-6b1a-853e-6107
    // The grid is kept between repaints, and follows the view.
    {
        const ViewState was = v.view();
        // A pixel of the grabbed view, at a screen place (in device
        // pixels: on a Retina screen the image has twice as many).
        auto pixel = [](const QImage &img, QPointF at) {
            const qreal r = img.devicePixelRatio();
            return img.pixelColor(int(std::floor(at.x() * r)),
                                  int(at.y() * r));
        };
        auto gridAt = [&](QPointF world) {
            return pixel(v.grab().toImage(), v.toScreen(world));
        };
        const QColor back = ViewSettings::current().background;
        v.setView({{0, 0}, 10}, false); // y -15.5: between grid rows
        bool line = gridAt({10, -15.5}) != back;
        v.setView({{0.5, 0}, 10}, false); // half a step: the line moves
        QPointF old = v.toScreen({10.5, -15.5}); // where it was on screen
        QImage moved = v.grab().toImage();
        bool follows =
            pixel(moved, old) == back && gridAt({10, -15.5}) != back;
        v.update(); // a repaint for a mouse move: the same grid
        bool kept = gridAt({10, -15.5}) != back;
        check("grid kept, and follows the view", line && follows && kept);
        v.setView(was, false);
    }
    // @impl 0f87-6b1a-783f-f0ed
    // The unit of new drawings, chosen in Settings and kept.
    {
        bool imperialListed = false;
        QTimer::singleShot(0, [&] {
            auto *d =
                qobject_cast<QDialog *>(QApplication::activeModalWidget());
            auto *system = d ? d->findChild<QComboBox *>("unitSystem")
                             : nullptr;
            auto *unit = d ? d->findChild<QComboBox *>("unit") : nullptr;
            if (!system || !unit) {
                if (d)
                    d->reject();
                return;
            }
            system->setCurrentIndex(1);
            imperialListed = unit->currentText() == "in" &&
                             unit->findText("ft") >= 0 &&
                             unit->findText("mm") < 0;
            unit->setCurrentText("ft");
            d->accept();
        });
        window.findChild<QAction *>("settings")->trigger();
        check("settings: imperial units listed", imperialListed);
        check("settings: unit of new drawings",
              ViewSettings::current().unit == "ft");
        ViewSettings reread;
        reread.load();
        check("settings: unit kept", reread.unit == "ft");
        ViewSettings::current() = saved;
        saved.save();
    }
    // @impl 0f87-6b1a-933d-d70d
    // The renderer: chosen in Settings and kept; the GPU where OpenGL
    // is there, the CPU otherwise (the offscreen test platform has none).
    {
        bool listed = false;
        QTimer::singleShot(0, [&] {
            auto *d =
                qobject_cast<QDialog *>(QApplication::activeModalWidget());
            auto *r = d ? d->findChild<QComboBox *>("renderer") : nullptr;
            if (!r) {
                if (d)
                    d->reject();
                return;
            }
            listed = r->count() == 2 && r->currentIndex() == 0;
            r->setCurrentIndex(1);
            d->accept();
        });
        window.findChild<QAction *>("settings")->trigger();
        ViewSettings reread;
        reread.load();
        const bool gpu = v.renderer() == Viewer::Renderer::Gpu;
        check("settings: renderer chosen and kept",
              listed && ViewSettings::current().gpu && reread.gpu);
        check("renderer: the GPU where OpenGL is there",
              gpu == GpuSurface::available());
        if (gpu) { // the same picture as the CPU's
            v.setView({{0, 0}, 10}, false);
            QApplication::processEvents(); // the GPU draws the new view
            QImage onGpu = v.grab().toImage();
            v.setRenderer(Viewer::Renderer::Cpu);
            QImage onCpu = v.grab().toImage();
            QPointF o = v.toScreen({10, -15.5});
            check("renderer: the GPU draws as the CPU",
                  onGpu.size() == onCpu.size() &&
                      onGpu.pixelColor(o.toPoint()) ==
                          onCpu.pixelColor(o.toPoint()));
        }
        ViewSettings::current() = saved;
        saved.save();
        v.setRenderer(Viewer::Renderer::Cpu);
        check("renderer: back to the CPU",
              v.renderer() == Viewer::Renderer::Cpu);
    }

    // --- the view toolbar ---
    // @impl 0f87-6b1a-a49c-c727
    {
        auto act = [&](const char *name) {
            return window.findChild<QAction *>(name);
        };
        auto *bar = window.findChild<QToolBar *>("viewBar");
        QStringList names;
        if (bar)
            for (QAction *a : bar->actions())
                if (!a->isSeparator())
                    names << a->objectName();
        check("view toolbar: its buttons",
              names == QStringList{"fitAll", "undoView", "redoView",
                                   "hideShow", "hiddenWorld", "allLayers",
                                   "otherTabs"});
        auto line = [&](double x0, double y0, double x1, double y1) {
            auto r = core.run("feature.create",
                              {{"type", "line"},
                               {"refs", {{x0, y0}, {x1, y1}}}});
            return r ? (*r)["id"].get<std::string>() : std::string();
        };
        const std::string near = line(700, 700, 720, 700);
        const std::string far = line(90000, 90000, 90010, 90000);
        auto underIt = [&](const std::string &id, QPointF at) {
            Under u = core.under(at, 0.5);
            return std::find(u.features.begin(), u.features.end(), id) !=
                   u.features.end();
        };
        auto hidden = [&](const std::string &id) {
            const Shape *sh = core.shape(id);
            return sh && sh->hidden;
        };
        // Hide/Show: the selection goes to the hidden world, with its
        // end points; nothing of it is shown or offered to a click.
        check("hide/show: off without a selection",
              (core.setSelection({}), !act("hideShow")->isEnabled()));
        core.setSelection({far});
        check("hide/show: on with one", act("hideShow")->isEnabled());
        act("hideShow")->trigger();
        const Shape *farLine = core.shape(far);
        const std::string end =
            farLine ? farLine->data["refs"][0].get<std::string>() : "";
        check("hide/show: hidden, with its end points",
              hidden(far) && hidden(end) && core.selection().empty() &&
                  !core.shown(*core.shape(far)));
        // Fit All In: what is shown, not the hidden.
        act("fitAll")->trigger();
        check("fit all in: not the hidden",
              v.rect().contains(v.toScreen({710, 700}).toPoint()) &&
                  !v.rect().contains(v.toScreen({90000, 90000}).toPoint()));
        check("undo view change: back",
              (act("undoView")->trigger(),
               !v.rect().contains(v.toScreen({710, 700}).toPoint()) ||
                   act("redoView")->isEnabled()));
        act("redoView")->trigger();
        // The hidden world: only the hidden, tinted, to select there.
        QPoint empty = v.toScreen({710, 730}).toPoint();
        QColor before = v.grab().toImage().pixelColor(empty);
        act("hiddenWorld")->setChecked(true);
        QColor tinted = v.grab().toImage().pixelColor(empty);
        check("hidden world: the hidden shown, the shown hidden",
              core.shown(*core.shape(far)) &&
                  !core.shown(*core.shape(near)) &&
                  !underIt(near, {710, 700}) && tinted != before);
        core.setSelection({far});
        act("hideShow")->trigger();
        check("hidden world: hide/show shows again",
              !hidden(far) && !hidden(end) && !core.shown(*core.shape(far)));
        act("hiddenWorld")->setChecked(false);
        check("shown world: back", core.shown(*core.shape(far)) &&
                                       underIt(near, {710, 700}));
        // Show All Layers: the hidden layers' features too.
        const std::string layer = core.shape(near)->layer;
        core.run("layer.setVisible", {{"layer", layer}, {"visible", false}});
        bool gone = !core.shown(*core.shape(near)) &&
                    !underIt(near, {710, 700});
        act("allLayers")->setChecked(true);
        check("show all layers: the hidden layers' too",
              gone && core.shown(*core.shape(near)) &&
                  underIt(near, {710, 700}));
        act("allLayers")->setChecked(false);
        core.run("layer.setVisible", {{"layer", layer}, {"visible", true}});
        // Show Other Tabs: another tab's geometry, faint, to snap to.
        core.run("tab.create", nlohmann::json::object());
        bool offered = underIt(near, {710, 700});
        act("otherTabs")->setChecked(false);
        check("show other tabs: on by default, off on demand",
              offered && !underIt(near, {710, 700}));
        act("otherTabs")->setChecked(true);
        // Undone, back to before the first line.
        for (int i = 0; i < 12 && core.shape(near); ++i)
            core.run("edit.undo", nlohmann::json());
        check("view toolbar: undone", !core.shape(near) && !core.shape(far));
    }

    // --- icons: disabled ones drawn whole, in gray ---
    // @impl 0f87-6b1a-e0b2-5aac
    {
        bool whole = true;
        for (const char *name : {"cutClip", "copy", "paste", "undo"})
            for (qreal ratio : {1.0, 2.0}) {
                QIcon icon = dpIcon(name, IconStyle::Geometry);
                auto ink = [&](QIcon::Mode mode, QColor *color) {
                    QImage im = icon.pixmap(QSize(24, 24), ratio, mode)
                                    .toImage();
                    int n = 0;
                    for (int y = 0; y < im.height(); ++y)
                        for (int x = 0; x < im.width(); ++x)
                            if (QColor c = im.pixelColor(x, y);
                                c.alpha() == 255) {
                                ++n;
                                *color = c;
                            }
                    return n;
                };
                QColor on, off;
                int normal = ink(QIcon::Normal, &on);
                int disabled = ink(QIcon::Disabled, &off);
                whole = whole && normal > 0 && disabled == normal &&
                        off.rgb() == palette::disabled.rgb();
            }
        check("icons: disabled ones drawn whole, in gray", whole);
        // @impl 0f87-6b1b-d5e6-e931
        // The same outlines under a French locale, whose decimal point is
        // a comma: the path data's ".5" must still be a half.
        const char *d = "M5 19l2.757 -7.351a1 1 0 0 1 .936 -.649h12.307";
        QPainterPath inC = svgPath(d);
        const std::string was = std::setlocale(LC_NUMERIC, nullptr);
        const bool french = std::setlocale(LC_NUMERIC, "fr_FR.UTF-8") ||
                            std::setlocale(LC_NUMERIC, "fr_FR.utf8") ||
                            std::setlocale(LC_NUMERIC, "French_France");
        QPainterPath inFrench = svgPath(d);
        std::setlocale(LC_NUMERIC, was.c_str());
        check("icons: read whatever the locale",
              inC.elementCount() > 3 && inC == inFrench &&
                  std::abs(inC.currentPosition().x() - 21.0) < 1e-9);
        if (!french)
            std::printf("note: no French locale here to test with\n");
    }

    // --- custom attributes and graphics ---
    // @impl 0f87-6b1c-26e7-0de1
    {
        v.setView({{900, 900}, 10}, false);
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
        window.attributeDialogShown = [&](QDialog &d) {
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
        window.attributeDialogShown = nullptr;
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
        QPointF on = v.toScreen({896, 900});
        for (int dy = -2; dy <= 2; ++dy) {
            QColor c = img.pixelColor(int(on.x()), int(on.y()) + dy);
            green = green || (c.green() > 120 && c.red() < 80 &&
                              c.blue() < 80);
        }
        check("graphics: the line drawn in its color", green);
        QPointF m = v.toScreen({900, 906}) + QPointF(4, 0);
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

    // --- shift kept on a curve: the end goes where the direction
    // meets it ---
    // @impl 0f87-6b1f-f1df-5886
    {
        v.setView({{620, 600}, 10}, false);
        core.setSelection({});
        auto lineFrom = [&](QPointF from, QPointF to,
                            Qt::KeyboardModifiers mods) -> const Shape * {
            v.setTool(Viewer::Tool::Select);
            window.toolAction(Viewer::Tool::Line)->trigger();
            click(&v, v.toScreen(from));
            click(&v, v.toScreen(to), mods);
            const Shape *found = nullptr;
            for (const Shape &sh : core.shapes())
                if (sh.type == "line")
                    found = &sh;
            return found;
        };
        auto near = [](QPointF a, QPointF b) {
            return QLineF(a, b).length() < 1e-6;
        };
        const Shape *wall = lineFrom({640, 590}, {640, 615}, {});
        const std::string wallId = wall ? wall->id : std::string();
        // Shift, the mouse on the wall above the start's level: the
        // end lands on the wall, level with the start.
        const Shape *drawn =
            lineFrom({610, 600}, {640.1, 603.5}, Qt::ShiftModifier);
        check("shift on a line: horizontal, on it",
              drawn && drawn->id != wallId &&
                  near(drawn->b, {640, 600}),
              drawn ? QString("end %1, %2")
                          .arg(drawn->b.x())
                          .arg(drawn->b.y())
                    : QString("no line"));
        // Its end point is anchored to the wall.
        bool held = false;
        if (drawn && drawn->data.contains("refs"))
            if (const Shape *end =
                    core.shape(drawn->data["refs"][1].get<std::string>()))
                held = end->data.value("anchors", json::array())
                           .dump()
                           .find(wallId) != std::string::npos;
        check("shift on a line: held on it", held,
              drawn ? QString::fromStdString(drawn->data.dump())
                    : QString());
        // Without shift, the mouse's place on the wall, as before.
        drawn = lineFrom({610, 598}, {640.1, 606}, {});
        check("no shift on a line: where the mouse is",
              drawn && std::abs(drawn->b.x() - 640) < 1e-6 &&
                  std::abs(drawn->b.y() - 606) < 0.5);
        // A polyline from off the grid: shift keeps the direction,
        // to where it crosses a grid line, as the line tool does.
        v.setTool(Viewer::Tool::Select);
        window.toolAction(Viewer::Tool::Polyline)->trigger();
        click(&v, v.toScreen({610.3, 580.2}));
        click(&v, v.toScreen({619, 580.5}), Qt::ShiftModifier);
        key(&v, Qt::Key_Return);
        drawn = nullptr;
        for (const Shape &sh : core.shapes())
            if (sh.type == "line")
                drawn = &sh;
        check("shift in a polyline: from its last point",
              drawn && (near(drawn->b, {619, 580.2}) ||
                        near(drawn->a, {619, 580.2})),
              drawn ? QString("%1, %2 to %3, %4")
                          .arg(drawn->a.x())
                          .arg(drawn->a.y())
                          .arg(drawn->b.x())
                          .arg(drawn->b.y())
                    : QString("no line"));
        v.setTool(Viewer::Tool::Select);
    }

    // --- symbols: a point drawn as one, a marker annotation ---
    // @impl 0f87-6b1c-3f2d-be22
    {
        v.setView({{950, 900}, 10}, false);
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
        window.symbolChooserShown = [&](QDialog &d) {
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
              inked(v.toScreen({980, 916}), 30) > 20 &&
                  inked(v.toScreen({950, 900}), 14) > 10);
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
        window.symbolChooserShown = nullptr;
        // Unchecked, the annotation goes.
        r = rowOf("annotation");
        if (r >= 0)
            table.item(r, 1)->setCheckState(Qt::Unchecked);
        check("symbols: the annotation unchecked, gone",
              !style().contains("annotation") &&
                  style().value("point", "") == "svg");
        core.setSelection({});
    }

    // --- values: an annotation's is not edited, a blocked one refused ---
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

    // --- editing in the cells: a change rebuilds the table ---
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

    // --- distance between two lines ---
    for (const char *tool : {"tool:distance", "tool:distanceNote"})
        for (bool crossing : {false, true}) {
            core.run("document.new", {{"unit", "mm"}});
            auto line = [&](json refs) {
                core.run("feature.create",
                         {{"type", "line"}, {"refs", refs}});
            };
            line({{0, 0}, {40, 0}});
            line({{0, 20}, {40, crossing ? 35 : 20}});
            v.setView({{0, 10}, 6}, false);
            window.toolAction(tool)->trigger();
            click(&v, v.toScreen({13, 0}));
            click(&v, v.toScreen({13, crossing ? 24.875 : 20}));
            click(&v, v.toScreen({-20, 10}));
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
            click(&v, v.toScreen({-20, 10}) +
                          (crossing ? QPointF() : QPointF(-9, 0)));
            check("distance of two lines: its note",
                  core.selection() == std::vector<std::string>{id}, tool);
        }

    // --- the default styles, for the screen and for print ---
    {
        core.run("document.new", {{"unit", "mm"}});
        auto make = [&](json p) {
            return (*core.run("feature.create", p))["id"]
                .get<std::string>();
        };
        std::string line =
            make({{"type", "line"}, {"refs", {{-30, 0}, {30, 0}}}});
        std::string own =
            make({{"type", "line"}, {"refs", {{-30, -10}, {30, -10}}}});
        core.run("feature.style",
                 {{"ids", {own}},
                  {"style", {{"color", "#00a000"}, {"width", 2}}}});
        make({{"type", "circle"}, {"refs", {{0, 25}}}, {"params", {8}}});
        make({{"type", "length"},
              {"refs", {line}},
              {"props", {{"constraint", false}, {"leader", {0, 12}}}}});
        core.setSelection({});
        v.setView({{0, 5}, 5}, false);
        // The ink of a color across a level line, at x: its thickness.
        auto across = [](const QImage &img, QPointF at, const QColor &c) {
            int n = 0;
            for (int dy = -12; dy <= 12; ++dy) {
                const QPoint q = at.toPoint() + QPoint(0, dy);
                if (!img.rect().contains(q))
                    continue;
                const QColor got = img.pixelColor(q);
                n += std::abs(got.red() - c.red()) < 40 &&
                     std::abs(got.green() - c.green()) < 40 &&
                     std::abs(got.blue() - c.blue()) < 40;
            }
            return n;
        };
        auto seen = [&] { return v.grab().toImage(); };
        auto page = [&] { // 1:1, the page's center on the drawing's
            QImage img(400, 300, QImage::Format_ARGB32);
            img.fill(Qt::white);
            QPainter p(&img);
            v.paintPage(p, img.size(), 1.0);
            return img;
        };
        const QRectF box = *v.drawingExtent(false);
        auto onPage = [&](QPointF w) {
            const double k = 72 / 25.4;
            return QPointF(200 + (w.x() - box.center().x()) * k,
                           150 - (w.y() - box.center().y()) * k);
        };
        const QImage viewBefore = seen();
        const Styles builtIn;

        // Opens the dialog, as the menu does, and fills it in.
        bool opened = false;
        auto dialog = [&](const std::function<void(QDialog &)> &fill,
                          bool accept) {
            QTimer::singleShot(0, [&, accept] {
                auto *d = qobject_cast<QDialog *>(
                    QApplication::activeModalWidget());
                opened = d && d->objectName() == "styles";
                if (!d)
                    return;
                if (opened)
                    fill(*d);
                accept ? d->accept() : d->reject();
            });
            window.findChild<QAction *>("styles")->trigger();
        };
        auto number = [](QDialog &d, const char *name, double value) {
            if (auto *b = d.findChild<QDoubleSpinBox *>(name))
                b->setValue(value);
        };
        auto choose = [](QDialog &d, const char *name, const char *value) {
            if (auto *b = d.findChild<QComboBox *>(name))
                b->setCurrentIndex(b->findData(QString(value)));
        };
        auto color = [](QDialog &d, const char *name, const QColor &c) {
            QTimer::singleShot(0, [c] {
                if (auto *pick = qobject_cast<QColorDialog *>(
                        QApplication::activeModalWidget())) {
                    pick->setCurrentColor(c);
                    pick->accept();
                }
            });
            if (auto *b = d.findChild<QPushButton *>(name))
                b->click();
        };
        const QColor blue(0, 0, 200), red(200, 0, 0);

        // Cancelled: seen while it is open, then as it was.
        int during = 0;
        dialog(
            [&](QDialog &d) {
                color(d, "screen.line.color", blue);
                number(d, "screen.line.width", 7);
                during = across(seen(), v.toScreen({-20, 0}), blue);
            },
            false);
        check("styles: the dialog opens from the menu", opened);
        check("styles: seen at once in the view", during >= 6,
              QString::number(during));
        check("styles: cancelled, as they were",
              Styles::current().screen == builtIn.screen &&
                  seen() == viewBefore);

        // Accepted: the screen's and print's, apart.
        dialog(
            [&](QDialog &d) {
                color(d, "screen.line.color", blue);
                number(d, "screen.line.width", 5);
                color(d, "print.line.color", red);
                number(d, "print.line.width", 2);
                choose(d, "print.circle.line", "dash");
            },
            true);
        const QImage view = seen(), paper = page();
        int onScreen = across(view, v.toScreen({-20, 0}), blue);
        int printed = across(paper, onPage({-20, 0}), red);
        check("styles: the screen's, in pixels", onScreen >= 4 && onScreen <= 6,
              QString::number(onScreen));
        check("styles: print's, in millimeters", // 2 mm are 5.7 points
              printed >= 5 && printed <= 7, QString::number(printed));
        check("styles: each medium its own",
              across(view, v.toScreen({-20, 0}), red) == 0 &&
                  across(paper, onPage({-20, 0}), blue) == 0);
        const QColor green(0, 0xa0, 0);
        check("styles: a feature's own graphics win",
              across(view, v.toScreen({-20, -10}), green) >= 1 &&
                  across(view, v.toScreen({-20, -10}), blue) == 0 &&
                  across(paper, onPage({-20, -10}), green) >= 1 &&
                  across(paper, onPage({-20, -10}), red) == 0);
        Styles reread;
        reread.load();
        check("styles: kept", reread.screen == Styles::current().screen &&
                                  reread.print == Styles::current().print &&
                                  reread.print != builtIn.print);

        // The note's text: higher, more ink; other symbols for points.
        auto differ = [](const QImage &a, const QImage &b, const QRect &in) {
            int n = 0;
            for (int x = in.left(); x <= in.right(); ++x)
                for (int y = in.top(); y <= in.bottom(); ++y)
                    n += a.rect().contains(x, y) &&
                         a.pixel(x, y) != b.pixel(x, y);
            return n;
        };
        dialog([&](QDialog &d) { number(d, "screen.annotation.text", 40); },
               true);
        const QPoint label = v.toScreen({0, 12}).toPoint();
        check("styles: a note's text size",
              differ(view, seen(), QRect(label - QPoint(40, 45),
                                         QSize(80, 45))) > 300);
        // Another font, the same height: for the family whose digits are
        // the furthest from the interface's in width.
        auto widthIn = [&](const QString &family) {
            QFont f = v.font();
            f.setFamily(family);
            f.setPixelSize(40);
            return QFontMetricsF(f).horizontalAdvance("60");
        };
        QString other;
        double furthest = 0;
        const double usual = widthIn(v.font().family());
        for (const QString &family : QFontDatabase::families())
            if (double d = std::abs(widthIn(family) - usual);
                !QFontDatabase::isPrivateFamily(family) && d > furthest) {
                furthest = d;
                other = family;
            }
        const QByteArray family = other.toUtf8();
        const QImage usualFont = seen(), usualPage = page();
        dialog(
            [&](QDialog &d) {
                choose(d, "screen.annotation.font", family.constData());
                choose(d, "print.annotation.font", family.constData());
                number(d, "print.annotation.text", 10);
            },
            true);
        // (Offscreen on Windows, Qt has no font but those of
        // QT_QPA_FONTDIR: without, there is none to choose.)
        check("styles: a note's font",
              other.isEmpty() ||
                  (Styles::current()
                               .of(Medium::Screen, Entity::Annotation)
                               .font == other &&
                   differ(usualFont, seen(),
                          QRect(label - QPoint(60, 50), QSize(120, 60))) > 50),
              other.isEmpty() ? "no font to choose" : other);
        const QPoint paperLabel = onPage({0, 12}).toPoint();
        check("styles: a note's text in print",
              differ(usualPage, page(),
                     QRect(paperLabel - QPoint(30, 32), QSize(60, 32))) >
                  100);
        reread.load();
        check("styles: the text's, kept",
              reread.screen == Styles::current().screen &&
                  reread.print == Styles::current().print);
        make({{"type", "point"}, {"params", {20, 25}}});
        const QImage cross = seen();
        dialog(
            [&](QDialog &d) {
                choose(d, "screen.point.point", "square");
                number(d, "screen.point.size", 20);
            },
            true);
        const QPoint at = v.toScreen({20, 25}).toPoint();
        check("styles: a point's symbol and size",
              differ(cross, seen(), QRect(at - QPoint(11, 11),
                                          QSize(23, 23))) > 60);
        const QImage smallName = seen();
        dialog([&](QDialog &d) { number(d, "screen.point.text", 40); },
               true);
        check("styles: a point's name's size",
              differ(smallName, seen(), QRect(at + QPoint(12, -50),
                                              QSize(60, 38))) > 100);

        // Restore Defaults: the tab shown only.
        dialog(
            [&](QDialog &d) {
                d.findChild<QTabWidget *>("media")->setCurrentIndex(1);
                d.findChild<QDialogButtonBox *>()
                    ->button(QDialogButtonBox::RestoreDefaults)
                    ->click();
            },
            true);
        check("styles: the built-in look back, for the tab shown",
              Styles::current().print == builtIn.print &&
                  Styles::current().screen != builtIn.screen &&
                  page() != paper);
        Styles::current() = Styles();
        Styles::current().save();
        check("styles: nothing saved for the built-in look",
              QSettings().allKeys().filter("styles/").isEmpty());
    }

    // --- walls ---
    {
        core.run("document.new", {{"unit", "mm"}});
        auto make = [&](json p) {
            return (*core.run("feature.create", p))["id"]
                .get<std::string>();
        };
        // A corner, and a partition against the first wall.
        const std::string across =
            make({{"type", "line"}, {"refs", {{-40, 0}, {40, 0}}}});
        const std::string up = make(
            {{"type", "line"},
             {"refs", {"end(" + across + ")", {40, 50}}}});
        const std::string partition =
            make({{"type", "line"}, {"refs", {{0, 0}, {0, 50}}}});
        core.setSelection({});
        v.setView({{0, 20}, 5}, false);
        bool asked = false, refused = false;
        auto start = [&](const char *width, const char *side, bool accept) {
            QTimer::singleShot(0, [&, width, side, accept] {
                auto *d = qobject_cast<QDialog *>(
                    QApplication::activeModalWidget());
                asked = d && d->objectName() == "wall";
                if (!asked) {
                    if (d)
                        d->reject();
                    return;
                }
                auto *w = d->findChild<QLineEdit *>("wallWidth");
                auto *ok = d->findChild<QDialogButtonBox *>()->button(
                    QDialogButtonBox::Ok);
                w->setText("wide");
                refused = !ok->isEnabled();
                w->setText(width);
                auto *s = d->findChild<QComboBox *>("wallSide");
                s->setCurrentIndex(s->findData(QString(side)));
                accept && ok->isEnabled() ? d->accept() : d->reject();
            });
            window.findChild<QAction *>("wall")->trigger();
        };
        auto wallsMade = [&] {
            std::vector<const Shape *> w;
            for (const Shape &s : core.shapes())
                if (s.type == "wall" && s.active)
                    w.push_back(&s);
            return w;
        };
        auto is = [](QColor got, QColor c) {
            return std::abs(got.red() - c.red()) < 12 &&
                   std::abs(got.green() - c.green()) < 12 &&
                   std::abs(got.blue() - c.blue()) < 12;
        };
        auto seen = [&](QPointF w) {
            return v.grab().toImage().pixelColor(v.toScreen(w).toPoint());
        };
        const QColor fill = Styles::current()
                                .of(Medium::Screen, Entity::Wall)
                                .fill;

        start("1 cm", "center", false);
        check("wall: asks for a width and a position", asked);
        check("wall: what is no width is refused", refused);
        check("wall: cancelled, Select stays",
              v.tool() == Viewer::Tool::Select && wallsMade().empty() &&
                  !window.findChild<QAction *>("wall")->isChecked());

        // The lines selected, at once.
        core.setSelection({across, up});
        start("1 cm", "center", true);
        check("wall: the lines selected become walls",
              wallsMade().size() == 2 && v.tool() == Viewer::Tool::Select);
        // Then by clicks, until Escape.
        core.setSelection({});
        start("10", "center", true);
        const bool waits = v.tool() == Viewer::Tool::Wall;
        click(&v, v.toScreen({0, 30}));
        const bool goesOn = v.tool() == Viewer::Tool::Wall;
        v.setTool(Viewer::Tool::Select);
        check("wall: a line clicked becomes one",
              waits && goesOn && wallsMade().size() == 3);
        mouse(&v, QEvent::MouseMove, v.toScreen({-60, 40}), Qt::NoButton,
              Qt::NoButton);

        // Filled, joined, the line as construction.
        check("wall: filled", is(seen({-20, 3}), fill) &&
                                  is(seen({37, 20}), fill),
              seen({-20, 3}).name());
        check("wall: no line where two meet",
              is(seen({42, 3}), fill) && is(seen({3, 5}), fill) &&
                  !is(seen({-20, 5}), fill),
              seen({42, 3}).name() + " " + seen({3, 5}).name());
        const std::vector<std::vector<QLineF>> sides = [&] {
            std::vector<QPolygonF> p;
            for (const Shape *w : wallsMade())
                p.insert(p.end(), w->areas.begin(), w->areas.end());
            return walls::joined(p);
        }();
        double around = 0;
        for (const auto &lines : sides)
            for (const QLineF &l : lines)
                around += l.length();
        // The L's outside 85 + 55, inside 75 + 45, its ends 2 x 10; the
        // partition takes 10 and adds 2 x 45 + 10.
        check("wall: one outline around them",
              std::abs(around - (140 + 120 + 20 - 10 + 100)) < 1e-3,
              QString::number(around));
        const Shape *line = core.shape(across);
        check("wall: its line is drawn as construction",
              line->active && !line->construction &&
                  entityOf(*line) == Entity::Construction);

        // A click on a face, or inside, selects the wall.
        const std::string first = wallsMade()[0]->id;
        for (QPointF at : {QPointF(-20, 5), QPointF(-20, 2.5)}) {
            core.setSelection({});
            click(&v, v.toScreen(at));
            check("wall: selected by a click",
                  core.selection() == std::vector<std::string>{first});
        }
        QTableWidget &table = window.params();
        bool wide = false;
        for (int r = 0; r < table.rowCount(); ++r)
            if (table.item(r, 0) && table.item(r, 0)->text() == "width") {
                table.item(r, 1)->setText("2 cm");
                wide = true;
                break;
            }
        check("wall: its width typed in the parameter editor",
              wide && std::abs(core.shape(first)->areas[0].boundingRect()
                                   .top() + 10) < 1e-6);
        auto *side = window.findChild<QComboBox *>("sideBox");
        if (side) {
            side->setCurrentIndex(side->findData("right"));
            emit side->activated(side->currentIndex());
        }
        check("wall: its position, from the list",
              side && std::abs(core.shape(first)->areas[0].boundingRect()
                                   .top() + 20) < 1e-6);
        core.run("edit.undo");
        core.run("edit.undo");

        // A distance between two faces: the inside of the room.
        core.setSelection({});
        window.findChild<Viewer *>()->setFocus();
        for (const json &t : core.tools())
            if (t.value("name", "") == "distanceNote")
                v.setPluginTool(t);
        click(&v, v.toScreen({5, 30}));
        click(&v, v.toScreen({35, 30}));
        click(&v, v.toScreen({20, 40}));
        double inside = 0;
        for (const Shape &s : core.shapes())
            if (s.type == "distance")
                inside = s.data.value("measure", 0.0);
        check("wall: measured from face to face",
              std::abs(inside - 30) < 1e-6, QString::number(inside));

        // On paper: the walls, without their lines.
        QImage paper(400, 300, QImage::Format_ARGB32);
        paper.fill(Qt::white);
        {
            QPainter p(&paper);
            v.paintPage(p, paper.size(), 1.0);
        }
        const QRectF box = *v.drawingExtent(false);
        auto onPage = [&](QPointF w) {
            const double k = 72 / 25.4;
            return paper.pixelColor(
                QPointF(200 + (w.x() - box.center().x()) * k,
                        150 - (w.y() - box.center().y()) * k)
                    .toPoint());
        };
        const QColor grey =
            Styles::current().of(Medium::Print, Entity::Wall).fill;
        bool clean = true;
        for (double x = -35; x < -10; x += 0.5)
            clean = clean && is(onPage({x, 0}), grey);
        check("wall: printed filled, without its line", clean,
              onPage({-20, 0}).name());
        QSettings().remove("wall");
    }

    // --- openings ---
    {
        core.run("document.new", {{"unit", "mm"}});
        const std::string line =
            (*core.run("feature.create",
                       {{"type", "line"},
                        {"refs", {{0, 0}, {100, 0}}}}))["id"];
        core.run("geometry.wall", {{"ids", {line}}, {"width", 10}});
        core.setSelection({});
        v.setView({{50, 0}, 6}, false);
        auto start = [&](const char *tool, const char *width, bool accept) {
            bool asked = false;
            QTimer::singleShot(0, [&] {
                auto *d = qobject_cast<QDialog *>(
                    QApplication::activeModalWidget());
                asked = d && d->objectName() == "opening";
                if (asked)
                    d->findChild<QLineEdit *>("openingWidth")
                        ->setText(width);
                if (d)
                    asked && accept ? d->accept() : d->reject();
            });
            window.findChild<QAction *>(tool)->trigger();
            return asked;
        };
        auto openings = [&] {
            std::vector<const Shape *> o;
            for (const Shape &s : core.shapes())
                if (s.isOpening() && s.active)
                    o.push_back(&s);
            return o;
        };
        auto wallAreas = [&] {
            for (const Shape &s : core.shapes())
                if (s.isWall())
                    return s.areas.size();
            return std::size_t(0);
        };
        auto over = [&](QPointF w) {
            mouse(&v, QEvent::MouseMove, v.toScreen(w), Qt::NoButton,
                  Qt::NoButton);
        };
        auto near = [](QPointF a, double x, double y) {
            return std::hypot(a.x() - x, a.y() - y) < 1e-6;
        };
        check("opening: asks for a width; cancelled, Select stays",
              start("door", "20", false) &&
                  v.tool() == Viewer::Tool::Select && openings().empty());
        // A door, on the side of the mouse; shown before the click.
        start("door", "2 cm", true);
        over({30, 3});
        const QImage with = v.grab().toImage();
        over({30, 60});
        check("opening: shown where it would be",
              with.pixelColor(v.toScreen({30, 3}).toPoint()) !=
                  v.grab().toImage().pixelColor(
                      v.toScreen({30, 3}).toPoint()));
        click(&v, v.toScreen({30, 60}));
        check("opening: nothing off the walls",
              openings().empty() && v.tool() == Viewer::Tool::Door);
        click(&v, v.toScreen({30, 3}));
        check("opening: a door where clicked, the tool still on",
              openings().size() == 1 && v.tool() == Viewer::Tool::Door &&
                  openings()[0]->label() == "Door1" && wallAreas() == 2);
        std::vector<QPolygonF> drawn = walls::symbol(*openings()[0]);
        check("opening: its leaf and its arc, to that side",
              drawn.size() == 2 && near(drawn[0].back(), 20, 25) &&
                  near(drawn[1].back(), 40, 5));
        start("window", "20", true);
        click(&v, v.toScreen({75, -2}));
        v.setTool(Viewer::Tool::Select);
        check("opening: a window", openings().size() == 2 &&
                                       wallAreas() == 3 &&
                                       walls::symbol(*openings()[1]).size() ==
                                           3);
        over({50, 60});
        const QImage seen = v.grab().toImage();
        check("opening: the wall is open there",
              seen.pixelColor(v.toScreen({30, 3}).toPoint()) !=
                  seen.pixelColor(v.toScreen({50, 3}).toPoint()));

        // Selected in the gap, on the line, by the arc; not the wall.
        const std::string door = openings()[0]->id;
        for (QPointF at : {QPointF(30, 3), QPointF(30, 0),
                           QPointF(20 + 20 * std::sqrt(0.5),
                                   5 + 20 * std::sqrt(0.5))}) {
            core.setSelection({});
            click(&v, v.toScreen(at));
            check("opening: selected by a click",
                  core.selection() == std::vector<std::string>{door},
                  QString("%1,%2").arg(at.x()).arg(at.y()));
        }
        // Dragged along its wall.
        mouse(&v, QEvent::MouseButtonPress, v.toScreen({30, 3}),
              Qt::LeftButton, Qt::LeftButton);
        for (double x : {33.0, 36.0})
            mouse(&v, QEvent::MouseMove, v.toScreen({x, 9}), Qt::NoButton,
                  Qt::LeftButton);
        mouse(&v, QEvent::MouseButtonRelease, v.toScreen({36, 9}),
              Qt::LeftButton, Qt::NoButton);
        check("opening: slides in its wall",
              std::abs(core.shape(door)->areas[0][0].x() - 26) < 0.2 &&
                  std::abs(core.shape(line)->a.y()) < 1e-9,
              QString::number(core.shape(door)->areas[0][0].x()));
        core.run("feature.set", {{"id", door}, {"params", {20}}});

        // The parameter editor.
        core.setSelection({door});
        auto pick = [&](const char *box, const char *value) {
            auto *b = window.params().findChild<QComboBox *>(box);
            if (!b || b->findData(value) < 0)
                return false;
            b->setCurrentIndex(b->findData(value));
            emit b->activated(b->currentIndex());
            QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            return true;
        };
        bool set = pick("hingeBox", "end") && pick("swingBox", "right");
        drawn = walls::symbol(*core.shape(door));
        check("opening: hinge and swing, from the lists",
              set && near(drawn[0].back(), 40, -25) &&
                  near(drawn[1].back(), 20, -5));
        set = pick("fromBox", "end");
        check("opening: measured from the other end, it stays",
              set && near(core.shape(door)->areas[0][0], 20, -5) &&
                  core.shape(door)->data["params"][0] == 60);
        if (QMenu *menu = window.contextMenu(door)) {
            if (auto *flip = menu->findChild<QAction *>("flip:swing"))
                flip->trigger();
            delete menu;
        }
        check("opening: flipped from its menu",
              core.shape(door)->prop("swing") == "left");
        core.setSelection({door});
        QTableWidget &table = window.params();
        for (int r = 0; r < table.rowCount(); ++r)
            if (table.item(r, 0) && table.item(r, 0)->text() == "width") {
                table.item(r, 1)->setText("9 cm");
                break;
            }
        bool said = false;
        for (int r = 0; r < table.rowCount(); ++r)
            said = said || (table.item(r, 0) &&
                            table.item(r, 0)->text() == "problem");
        check("opening: too wide, it says so",
              said && !core.shape(door)->problem.isEmpty());
        core.run("edit.undo");
        check("opening: and no more after",
              core.shape(door)->problem.isEmpty());

        // On paper: the door's leaf, and nothing in a plain opening.
        core.run("feature.delete", {{"ids", {openings()[1]->id}}});
        core.run("geometry.opening",
                 {{"wall", line}, {"at", {75, 0}}, {"width", 20}});
        QImage paper(400, 300, QImage::Format_ARGB32);
        paper.fill(Qt::white);
        {
            QPainter p(&paper);
            v.paintPage(p, paper.size(), 1.0);
        }
        const QRectF box = *v.drawingExtent(false);
        auto dark = [&](QPointF w) {
            const double k = 72 / 25.4;
            const QPoint c(qRound(200 + (w.x() - box.center().x()) * k),
                           qRound(150 - (w.y() - box.center().y()) * k));
            int least = 255;
            for (int dx = -1; dx <= 1; ++dx)
                for (int dy = -1; dy <= 1; ++dy)
                    least = std::min(
                        least, paper.pixelColor(c + QPoint(dx, dy)).red());
            return least;
        };
        check("opening: printed, a door with its leaf",
              dark({40, 15}) < 160 && dark({75, 0}) == 255 &&
                  dark({75, 5}) == 255 && dark({55, 0}) < 230,
              QString("%1 %2 %3").arg(dark({40, 15})).arg(dark({75, 0}))
                  .arg(dark({55, 0})));
        core.setSelection({});
        QSettings().remove("opening");
    }

    // --- printing and PDF export ---
    {
        core.run("document.new", {{"unit", "mm"}});
        auto line = [&](const char *name, QPointF a, QPointF b) {
            json refs = {{a.x(), a.y()}, {b.x(), b.y()}};
            core.run("feature.create",
                     {{"type", "line"}, {"name", name}, {"refs", refs}});
        };
        line("W", {0, 0}, {100, 0});
        line("H", {0, 0}, {0, 50});
        core.run("feature.create",
                 {{"type", "horizontal"}, {"refs", {"W"}}});
        // Ink near a point of a page drawn in points, 2 points around.
        auto inkNear = [](const QImage &img, QPointF at) {
            for (int dx = -2; dx <= 2; ++dx)
                for (int dy = -2; dy <= 2; ++dy) {
                    QPoint q = at.toPoint() + QPoint(dx, dy);
                    if (img.rect().contains(q) &&
                        img.pixelColor(q).lightness() < 160)
                        return true;
                }
            return false;
        };
        auto pageOf = [&](QSizeF size, std::optional<double> ratio,
                          bool constraints = false) {
            QImage img(size.toSize(), QImage::Format_ARGB32);
            img.fill(Qt::white);
            {
                QPainter p(&img);
                v.paintPage(p, size, ratio, constraints);
            }
            return img;
        };
        // At 1:2, 100 mm is 50 mm on paper: 141.7 points, centered on
        // the drawing's middle (50, 25).
        const double pt = 72 / 25.4;
        QImage half = pageOf({300, 300}, 0.5);
        double y = 150 + 25 * 0.5 * pt;
        check("page at 1:2: the line its length on paper",
              inkNear(half, {150 - 50 * 0.5 * pt + 4, y}) &&
                  inkNear(half, {150 + 50 * 0.5 * pt - 4, y}) &&
                  !inkNear(half, {150 - 50 * 0.5 * pt - 8, y}) &&
                  !inkNear(half, {150 + 50 * 0.5 * pt + 8, y}));
        // Fitted: 92% of the page's width.
        QImage fitted = pageOf({400, 300}, std::nullopt);
        double k = 0.92 * 4; // points per mm
        y = 150 + 25 * k;
        check("page fitted: the drawing fills it",
              inkNear(fitted, {200 - 50 * k + 4, y}) &&
                  inkNear(fitted, {200 + 50 * k - 4, y}) &&
                  !inkNear(fitted, {200 - 50 * k - 8, y}));
        // Black on white: no grid, frame, constraint or color.
        bool gray = true;
        for (int x = 0; x < fitted.width() && gray; ++x)
            for (int yy = 0; yy < fitted.height() && gray; ++yy)
                gray = fitted.pixelColor(x, yy).hsvSaturation() < 40;
        check("page: black on white only", gray);
        // Constraints, when asked: the horizontal's mark, in black.
        auto inkCount = [](const QImage &img) {
            int n = 0;
            for (int x = 0; x < img.width(); ++x)
                for (int yy = 0; yy < img.height(); ++yy)
                    n += img.pixelColor(x, yy).lightness() < 160;
            return n;
        };
        QImage withConstraints = pageOf({400, 300}, std::nullopt, true);
        bool grayToo = true;
        for (int x = 0; x < withConstraints.width() && grayToo; ++x)
            for (int yy = 0; yy < withConstraints.height() && grayToo; ++yy)
                grayToo =
                    withConstraints.pixelColor(x, yy).hsvSaturation() < 40;
        check("page: constraints printed as annotations, in black",
              inkCount(withConstraints) > inkCount(fitted) + 20 && grayToo,
              QString("%1 against %2")
                  .arg(inkCount(withConstraints))
                  .arg(inkCount(fitted)));

        QTemporaryDir out;
        auto pdfBox = [](const QString &path) -> QSizeF {
            QFile f(path);
            if (!f.open(QIODevice::ReadOnly))
                return {};
            QByteArray data = f.readAll();
            if (!data.startsWith("%PDF"))
                return {};
            static const QRegularExpression box(
                "/MediaBox \\[\\s*0\\s+0\\s+([0-9.]+)\\s+([0-9.]+)");
            QRegularExpressionMatch m = box.match(QString::fromLatin1(data));
            return m.hasMatch() ? QSizeF(m.captured(1).toDouble(),
                                         m.captured(2).toDouble())
                                : QSizeF();
        };
        auto near = [](QSizeF a, QSizeF b) {
            return std::abs(a.width() - b.width()) < 1 &&
                   std::abs(a.height() - b.height()) < 1;
        };
        QString a3 = QDir(out.path()).filePath("a3.pdf");
        bool written = window.exportPdf(a3, QPageSize(QPageSize::A3),
                                        QPageLayout::Landscape, 0.5);
        check("export pdf: A3 landscape",
              written && near(pdfBox(a3), {1190.55, 841.89}),
              QString("%1 x %2")
                  .arg(pdfBox(a3).width())
                  .arg(pdfBox(a3).height()));

        // The dialog: the largest scale that fits is offered first.
        QString chosen = QDir(out.path()).filePath("chosen.pdf");
        QString offered, fitsText;
        // The preview: the page's box (white) and the drawing's (ink)
        // in it, in pixels.
        struct Seen {
            QRect page, ink;
        };
        auto seen = [](QWidget *w) {
            Seen r;
            if (!w)
                return r;
            QImage img = w->grab().toImage();
            int x0 = img.width(), y0 = img.height(), x1 = -1, y1 = -1;
            for (int y = 0; y < img.height(); ++y)
                for (int x = 0; x < img.width(); ++x)
                    if (img.pixelColor(x, y).lightness() >= 250) {
                        x0 = std::min(x0, x);
                        y0 = std::min(y0, y);
                        x1 = std::max(x1, x);
                        y1 = std::max(y1, y);
                    }
            if (x1 < 0)
                return r;
            r.page = QRect(QPoint(x0, y0), QPoint(x1, y1));
            int i0 = x1, j0 = y1, i1 = -1, j1 = -1;
            for (int y = y0 + 2; y < y1 - 2; ++y)
                for (int x = x0 + 2; x < x1 - 2; ++x)
                    if (img.pixelColor(x, y).lightness() < 128) {
                        i0 = std::min(i0, x);
                        j0 = std::min(j0, y);
                        i1 = std::max(i1, x);
                        j1 = std::max(j1, y);
                    }
            if (i1 >= 0)
                r.ink = QRect(QPoint(i0, j0), QPoint(i1, j1));
            return r;
        };
        Seen landscape, portrait;
        window.pdfDialogShown = [&](QDialog &d) {
            QTimer::singleShot(0, &d, [&] {
                auto *paper = d.findChild<QComboBox *>("paper");
                auto *scale = d.findChild<QComboBox *>("scale");
                auto *preview = d.findChild<QWidget *>("pagePreview");
                offered = scale->currentText(); // A4 landscape: 2:1
                fitsText = d.findChild<QLabel *>("fits")->text();
                landscape = seen(preview);
                paper->setCurrentIndex(
                    paper->findData(int(QPageSize::Letter)));
                d.findChild<QComboBox *>("orientation")
                    ->setCurrentIndex(1); // portrait
                portrait = seen(preview);
                d.findChild<QLineEdit *>("pdfPath")->setText(chosen);
                d.accept();
            });
        };
        window.findChild<QAction *>("exportPdf")->trigger();
        window.pdfDialogShown = nullptr;
        check("export pdf dialog: the largest scale that fits",
              offered == "2:1" && fitsText.contains("200"), offered);
        // A4 landscape is 297 x 210 mm; at 2:1 the 100 mm line is 200
        // of its 297 mm. Letter portrait is 612 x 792 points.
        auto aspect = [](QRect r) {
            return r.height() > 0 ? double(r.width()) / r.height() : 0;
        };
        check("export pdf preview: the page's shape and orientation",
              std::abs(aspect(landscape.page) - 297.0 / 210) < 0.03 &&
                  std::abs(aspect(portrait.page) - 612.0 / 792) < 0.03,
              QString("%1, %2")
                  .arg(aspect(landscape.page))
                  .arg(aspect(portrait.page)));
        double across = landscape.page.width() > 0
                            ? double(landscape.ink.width()) /
                                  landscape.page.width()
                            : 0;
        check("export pdf preview: the drawing at its scale",
              std::abs(across - 200.0 / 297) < 0.03, QString::number(across));
        check("export pdf dialog: letter portrait written",
              near(pdfBox(chosen), {612, 792}),
              QString("%1 x %2")
                  .arg(pdfBox(chosen).width())
                  .arg(pdfBox(chosen).height()));

        // Print: on a printer writing a PDF, fitted to its page.
        QString printed = QDir(out.path()).filePath("printed.pdf");
        QPrinter printer(QPrinter::HighResolution);
        printer.setOutputFormat(QPrinter::PdfFormat);
        printer.setOutputFileName(printed);
        printer.setPageSize(QPageSize(QPageSize::A4));
        check("print: fitted on the printer's page",
              window.printTo(printer, std::nullopt) &&
                  near(pdfBox(printed), {595.28, 841.89}),
              QString("%1 x %2")
                  .arg(pdfBox(printed).width())
                  .arg(pdfBox(printed).height()));

        // File > Print: our dialog, landscape for this wide drawing, the
        // constraints left out; the page printed is landscape.
        QString viaMenu = QDir(out.path()).filePath("menu.pdf");
        QString orientationOffered;
        window.printDialogShown = [&](QDialog &d) {
            QTimer::singleShot(0, &d, [&] {
                orientationOffered =
                    d.findChild<QComboBox *>("orientation")->currentText();
                d.findChild<QComboBox *>("constraints")->setCurrentIndex(1);
                d.accept();
            });
        };
        window.askPrinter = [&](QPrinter &pr) {
            pr.setOutputFormat(QPrinter::PdfFormat);
            pr.setOutputFileName(viaMenu);
            pr.setPageSize(QPageSize(QPageSize::A4));
            return true;
        };
        window.findChild<QAction *>("print")->trigger();
        window.printDialogShown = nullptr;
        window.askPrinter = nullptr;
        check("print dialog: landscape for a wide drawing, printed so",
              orientationOffered == "Landscape" &&
                  near(pdfBox(viaMenu), {841.89, 595.28}),
              QString("%1, %2 x %3")
                  .arg(orientationOffered)
                  .arg(pdfBox(viaMenu).width())
                  .arg(pdfBox(viaMenu).height()));
        check("print dialog: the constraints choice remembered",
              !QSettings().value("print/constraints", true).toBool());
        QSettings().remove("print/constraints");

        // A dimension placed away from what it measures: the page takes
        // its leader in, a constraint's only when constraints print.
        core.run("feature.create",
                 {{"type", "length"},
                  {"refs", {"H"}},
                  {"props", {{"constraint", false}, {"leader", {-30, 25}}}}});
        core.run("feature.create",
                 {{"type", "length"},
                  {"refs", {"W"}},
                  {"props", {{"leader", {50, -40}}}}});
        std::optional<QRectF> notes = v.drawingExtent(false);
        std::optional<QRectF> all = v.drawingExtent(true);
        check("page box: an annotation's leader in, a constraint's if asked",
              notes && all && std::abs(notes->left() + 30) < 1e-9 &&
                  std::abs(notes->top()) < 1e-9 &&
                  std::abs(all->top() + 40) < 1e-9);
    }

    // --- the local socket: a script changes the open drawing ---
    // @impl 0f87-6b1a-4b77-4b19
#ifndef _WIN32
    {
        QTemporaryDir sockets;
        QFile::setPermissions(sockets.path(), QFileDevice::ReadOwner |
                                                  QFileDevice::WriteOwner |
                                                  QFileDevice::ExeOwner);
        QString path = core.serve(QDir(sockets.path()).filePath("t.sock"));
        check("serving", !path.isEmpty() && core.socketPath() == path);
        int fd = socket(AF_UNIX, SOCK_STREAM, 0);
        sockaddr_un addr{};
        addr.sun_family = AF_UNIX;
        std::snprintf(addr.sun_path, sizeof addr.sun_path, "%s",
                      qPrintable(path));
        bool connected =
            fd >= 0 &&
            ::connect(fd, reinterpret_cast<sockaddr *>(&addr), sizeof addr) ==
                0;
        json call = {{"jsonrpc", "2.0"}, {"id", 1}, {"method", "tools/call"}};
        call["params"] = {{"name", "feature_create"},
                          {"arguments", {{"type", "point"},
                                         {"name", "FromScript"},
                                         {"params", {1, 2}}}}};
        std::string request = call.dump() + "\n";
        if (connected)
            connected = ::write(fd, request.data(), request.size()) ==
                        ssize_t(request.size());
        QElapsedTimer t;
        t.start();
        while (!shapeNamed("FromScript") && t.elapsed() < 3000)
            QApplication::processEvents(QEventLoop::AllEvents, 50);
        check("a script changes the open drawing",
              connected && shapeNamed("FromScript"));
        // A script switching tabs changes no version, but what is shown.
        std::string first = core.tabs().front().id;
        core.run("tab.create");
        json activate = {{"jsonrpc", "2.0"},
                         {"id", 2},
                         {"method", "tools/call"}};
        activate["params"] = {{"name", "tab_activate"},
                              {"arguments", {{"tab", first}}}};
        std::string again = activate.dump() + "\n";
        if (connected)
            connected = ::write(fd, again.data(), again.size()) ==
                        ssize_t(again.size());
        t.restart();
        while (core.activeTab().id != first && t.elapsed() < 3000)
            QApplication::processEvents(QEventLoop::AllEvents, 50);
        check("a script's tab switch shows",
              connected && core.activeTab().id == first);
        if (fd >= 0)
            ::close(fd);
    }
#endif

    std::printf("%d failed\n", failures);
    return failures ? 1 : 0;
}

// @impl 0f87-6b19-eaa1-5c6d
int takeScreenshots(MainWindow &window, Core &core, const QString &dir,
                    const QString &file)
{
    window.resize(1100, 720);
    QApplication::processEvents();
    if (!window.openFile(file))
        return 1;
    Viewer &v = window.viewer();
    v.reframe();
    v.zoomAt(v.toScreen({60, 20}), 0.9, false);
    auto at = [&](double x, double y) { return v.toScreen({x, y}); };
    auto save = [&](QWidget &w, const char *name) {
        QApplication::processEvents();
        QString path = QDir(dir).filePath(name);
        bool ok = w.grab().save(path);
        std::printf("%s %s\n", ok ? "saved" : "FAILED", qPrintable(path));
        return ok;
    };
    bool ok = true;

    // Every icon, at the toolbar's size and enlarged.
    {
        QStringList names = iconNames();
        const int cell = 96, columns = 8;
        int rows = int((names.size() + columns - 1) / columns);
        QImage sheet(columns * cell, rows * cell, QImage::Format_ARGB32);
        sheet.fill(Qt::white);
        QPainter p(&sheet);
        QFont f = p.font();
        f.setPixelSize(10);
        p.setFont(f);
        for (int i = 0; i < names.size(); ++i) {
            QPoint o((i % columns) * cell, (i / columns) * cell);
            QIcon icon = dpIcon(names[i], IconStyle::Geometry);
            p.drawPixmap(o + QPoint(8, 8), icon.pixmap(24));
            p.drawPixmap(o + QPoint(40, 8), icon.pixmap(48));
            p.setPen(Qt::darkGray);
            p.drawText(QRect(o.x(), o.y() + 70, cell, 20), Qt::AlignCenter,
                       names[i]);
        }
        p.end();
        QString path = QDir(dir).filePath("icons.png");
        bool saved = sheet.save(path);
        std::printf("%s %s\n", saved ? "saved" : "FAILED", qPrintable(path));
        ok = saved && ok;
    }

    // @impl 0f87-6b1c-3f2d-be22
    // The default symbol library, by category, each symbol at 48 and 24
    // pixels with its title.
    {
        const auto &symbols = dp::defaultLibrary().symbols;
        const int cell = 112, columns = 10;
        int rows = 0;
        std::string category;
        int col = columns;
        for (const dp::SymbolEntry &e : symbols) {
            if (e.category != category || col == columns) {
                rows += e.category != category ? 1 : 0; // its title row
                ++rows;
                col = 0;
                category = e.category;
            }
            ++col;
        }
        QImage sheet(columns * cell, rows * cell / 2 + rows * cell / 2,
                     QImage::Format_ARGB32);
        sheet.fill(Qt::white);
        QPainter p(&sheet);
        p.setRenderHint(QPainter::Antialiasing);
        QFont f = p.font();
        f.setPixelSize(10);
        p.setFont(f);
        int y = -cell;
        category.clear();
        col = columns;
        for (const dp::SymbolEntry &e : symbols) {
            if (e.category != category) {
                y += col == 0 ? 0 : cell;
                QFont b = f;
                b.setPixelSize(16);
                b.setBold(true);
                p.setFont(b);
                p.setPen(Qt::black);
                p.drawText(QRect(8, y, 400, cell / 2),
                           Qt::AlignLeft | Qt::AlignBottom,
                           QString::fromStdString(e.category));
                p.setFont(f);
                y += cell / 2;
                col = 0;
                category = e.category;
            } else if (col == columns) {
                y += cell;
                col = 0;
            }
            const SymbolArt *art = symbolArt(core, e.key);
            QPoint o(col * cell, y);
            if (art) {
                drawSymbol(p, *art, o + QPointF(40, 36), 48, Qt::black);
                drawSymbol(p, *art, o + QPointF(88, 36), 24, Qt::black);
            }
            p.setPen(Qt::darkGray);
            p.drawText(QRect(o.x() + 2, o.y() + 66, cell - 4, 40),
                       Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap,
                       QString::fromStdString(e.title));
            ++col;
        }
        p.end();
        QString path = QDir(dir).filePath("symbols.png");
        bool saved = sheet.copy(0, 0, sheet.width(), y + cell).save(path);
        std::printf("%s %s\n", saved ? "saved" : "FAILED", qPrintable(path));
        ok = saved && ok;
    }

    // The window, with the mouse over the hole.
    mouse(&v, QEvent::MouseMove, at(38, 20), Qt::NoButton, Qt::NoButton);
    ok = save(window, "window.png") && ok;

    // A line selected: purple, its fields in the parameter editor.
    click(&v, at(60, 28));
    mouse(&v, QEvent::MouseMove, at(75, 45), Qt::NoButton, Qt::NoButton);
    ok = save(window, "select.png") && ok;
    core.setSelection({});

    // A distance: two points clicked, its leader following the mouse.
    window.toolAction(QString("tool:distance"))->trigger();
    click(&v, at(0, 40));
    click(&v, at(30, 20));
    mouse(&v, QEvent::MouseMove, at(-6, 34), Qt::NoButton, Qt::NoButton);
    ok = save(v, "leader.png") && ok;
    key(&v, Qt::Key_Escape);

    // A guide dragged from the left ruler.
    QPointF r(Viewer::kRuler / 2, at(0, 20).y());
    mouse(&v, QEvent::MouseMove, r, Qt::NoButton, Qt::NoButton);
    mouse(&v, QEvent::MouseButtonPress, r, Qt::LeftButton, Qt::LeftButton);
    mouse(&v, QEvent::MouseMove, at(45, 20), Qt::NoButton, Qt::LeftButton);
    ok = save(v, "ruler.png") && ok;
    mouse(&v, QEvent::MouseButtonRelease, at(45, 20), Qt::LeftButton,
          Qt::NoButton);

    // @impl 0f87-6b1c-26e7-7408
    // A line of its own color and pattern, with attributes, selected:
    // its graphics and attributes in the editor, opened in the tree.
    if (auto made = core.run("feature.create",
                             {{"type", "line"},
                              {"name", "Pipe"},
                              {"refs", {{0, -25}, {60, -25}}},
                              {"style", {{"color", "#1f6fd0"},
                                         {"line", "dash-dot"},
                                         {"width", 3}}},
                              {"attributes",
                               {{{"name", "diameter"},
                                 {"type", "length"},
                                 {"value", 12}},
                                {{"name", "material"},
                                 {"type", "text"},
                                 {"value", "copper"}},
                                {{"name", "insulated"},
                                 {"type", "boolean"},
                                 {"value", true}}}}})) {
        core.setSelection({(*made)["id"]});
        window.resize(window.width(), 1100);
        QApplication::processEvents();
        for (QTreeWidgetItemIterator it(&window.tree()); *it; ++it)
            if ((*it)->text(0) == "Pipe") {
                (*it)->setExpanded(true);
                window.tree().scrollToItem((*it)->child(2));
            }
        window.params().scrollToBottom();
        ok = save(window, "attributes.png") && ok;
    }

    // @impl 0f87-6b1c-3f2d-be22
    // Points drawn as symbols, and with marker annotations, one with a
    // leader; the last one selected, its rows in the editor.
    {
        auto point = [&](const char *name, double x, double y,
                         const json &style) -> std::string {
            auto r = core.run("feature.create",
                              {{"type", "point"}, {"name", name},
                               {"params", {x, y}}, {"style", style}});
            return r ? (*r)["id"].get<std::string>() : std::string();
        };
        point("S1", 90, 40,
              {{"point", "svg"},
               {"marker", "draftpad/electrical/socket-outlet-earth"},
               {"size", 28}});
        point("S2", 110, 40,
              {{"point", "svg"},
               {"marker", "draftpad/electrical/light-point"},
               {"size", 28}});
        point("V1", 90, 15,
              {{"point", "dot"},
               {"annotation", {{"symbol", "draftpad/plumbing/gate-valve"},
                               {"offset", {10, 8}},
                               {"unit", "drawing"},
                               {"size", 9},
                               {"leader", true}}}});
        std::string last =
            point("D1", 112, 15,
                  {{"color", "#1f6fd0"},
                   {"annotation", {{"symbol", "draftpad/hvac/supply-diffuser"},
                                   {"offset", {24, 24}},
                                   {"unit", "px"},
                                   {"size", 30},
                                   {"leader", true}}}});
        core.setSelection({last});
        window.params().scrollToBottom();
        ok = save(window, "markers.png") && ok;
        // The chooser, as it opens on that symbol.
        window.symbolChooserShown = [&](QDialog &d) {
            QTimer::singleShot(0, &d, [&] {
                ok = save(d, "chooser.png") && ok;
                d.reject();
            });
        };
        window.findChild<QToolButton *>("annotationButton")->click();
        window.symbolChooserShown = nullptr;
    }
    return ok ? 0 : 1;
}
