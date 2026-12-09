#include "SelfTest.h"

#include "Core.h"
#include "MainWindow.h"

#include <dp/Session.h>

#include <QAction>
#include <QApplication>
#include <QDir>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QToolBar>
#include <QTreeWidget>
#include <QWheelEvent>

#include <cmath>
#include <cstdio>
#include <functional>

using json = nlohmann::json;

namespace {

int failures = 0;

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

double gap(QPointF a, QPointF b)
{
    return std::hypot(a.x() - b.x(), a.y() - b.y());
}

} // namespace

// @impl 0f87-6b19-a995-5566
int runSelfTest(MainWindow &window, Core &core, const QString &grab)
{
    window.resize(1000, 700);
    QApplication::processEvents();
    Viewer &v = window.viewer();
    v.setView({{0, 0}, 10}, false); // 10 pixels per mm
    check("plugins", core.run("types.list").value_or(json()).dump().find(
                         "\"line\"") != std::string::npos);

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
    bool lastIsP = tree.topLevelItemCount() > 0 &&
                   tree.topLevelItem(tree.topLevelItemCount() - 1)
                           ->text(0) == "P";
    // Two lines, a circle, four points; not the anonymous points.
    check("tree", lastIsP && tree.topLevelItemCount() == 7);
    tree.setCurrentItem(tree.topLevelItem(tree.topLevelItemCount() - 1));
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
    click(&v, v.toScreen({-60, 60}));
    check("a click on nothing clears it", core.selection().empty());
    tree.clearSelection();
    for (int i = 0; i < tree.topLevelItemCount(); ++i)
        if (tree.topLevelItem(i)->text(0) == "Circle1")
            tree.topLevelItem(i)->setSelected(true);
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

    // The origin reference is drawn, red.
    v.setView({{0, 0}, 10}, false);
    QImage img = v.grab().toImage();
    QPointF o = v.toScreen({0, 0}) * img.devicePixelRatio();
    QColor c = img.pixelColor(int(o.x() + 20 * img.devicePixelRatio()),
                              int(o.y()));
    check("origin reference", c.red() > 150 && c.green() < 120);

    if (!grab.isEmpty()) {
        v.reframe();
        core.run("feature.create", {{"type", "guide"},
                                    {"props", {{"orientation", "vertical"}}},
                                    {"params", {-20}}});
        core.run("feature.create", {{"type", "arc"},
                                    {"construction", true},
                                    {"params", {0, 0, 30, 10, 120}}});
        window.tree().setCurrentItem(window.tree().topLevelItem(0));
        QApplication::processEvents();
        window.grab().save(grab);
    }
    std::printf("%d failed\n", failures);
    return failures ? 1 : 0;
}
