// The tools: what clicks, drags and the selection make.
#include "SelfTest.h"

#include "Plane.h"

#include <QAction>
#include <QApplication>
#include <QContextMenuEvent>
#include <QImage>
#include <QLabel>
#include <QMenu>
#include <QTableWidget>
#include <QToolBar>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QWheelEvent>

using json = nlohmann::json;

using testinput::click;
using testinput::key;
using testinput::mouse;

namespace {

constexpr auto gap = plane::distance;

} // namespace

// The commands, one-shot or kept on, and the view's history.
void SelfTest::commands()
{
    QApplication::processEvents();
    port.set({{0, 0}, 10}, false); // 10 pixels per mm
    check("plugins", core.run("types.list").value_or(json()).dump().find(
                         "\"line\"") != std::string::npos);

    // Select is the command on at the start, in its own toolbar.
    QAction *selectCmd = window.toolAction(QString("select"));
    auto *selBar = window.findChild<QToolBar *>("selection");
    check("Select on by default",
          tools.tool() == Tool::Select && selectCmd->isChecked() &&
              selBar && selBar->actions().contains(selectCmd) &&
              !selectCmd->icon().isNull());
    window.toolAction(Tool::Line)->trigger();
    bool off = !selectCmd->isChecked();
    key(&v, Qt::Key_Escape);
    check("Select back after Escape", off && selectCmd->isChecked() &&
                                          tools.tool() == Tool::Select);
    window.toolAction(Tool::Circle)->trigger();
    selectCmd->trigger();
    check("Select ends a command", tools.tool() == Tool::Select &&
                                       selectCmd->isChecked());

    // A line from two clicks on empty space: two anonymous points.
    window.toolAction(Tool::Line)->trigger();
    click(&v, port.toScreen({0, 0}));
    click(&v, port.toScreen({20, 10}));
    check("line from clicks", count(core, "line", false) == 1 &&
                                  count(core, "point", true) == 2);
    check("one-shot ends", tools.tool() == Tool::Select);

    // A click on an existing point reuses it.
    window.toolAction(Tool::Line)->trigger();
    click(&v, port.toScreen({20, 10}) + QPointF(3, -2)); // within the snap
    click(&v, port.toScreen({20, -15}));
    check("snap reuses the point", count(core, "line", false) == 2 &&
                                       count(core, "point", true) == 3);

    // Shift quantizes through the core: 1 mm by default.
    window.toolAction(Tool::Point)->trigger();
    click(&v, port.toScreen({-7.3, 4.6}), Qt::ShiftModifier);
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
    window.toolAction(Tool::Circle)->trigger();
    click(&v, port.toScreen({40, 0}));
    click(&v, port.toScreen({45, 0}));
    bool circle = false;
    for (const Shape &s : core.shapes())
        if (s.kind == Shape::Kind::Circle && std::abs(s.radius - 5) < 1e-9)
            circle = true;
    check("circle", circle);

    // A double click on a toolbar button keeps the command on; Escape
    // ends it.
    auto *bar = window.findChild<QToolBar *>("features");
    QWidget *button = bar->widgetForAction(
        window.toolAction(Tool::Point));
    QPointF mid(button->width() / 2.0, button->height() / 2.0);
    mouse(button, QEvent::MouseButtonPress, mid, Qt::LeftButton,
          Qt::LeftButton);
    mouse(button, QEvent::MouseButtonRelease, mid, Qt::LeftButton,
          Qt::NoButton);
    mouse(button, QEvent::MouseButtonDblClick, mid, Qt::LeftButton,
          Qt::LeftButton);
    mouse(button, QEvent::MouseButtonRelease, mid, Qt::LeftButton,
          Qt::NoButton);
    click(&v, port.toScreen({-30, -30}));
    click(&v, port.toScreen({-30, -40}));
    check("double click keeps it on",
          tools.tool() == Tool::Point && tools.persistent());
    key(&v, Qt::Key_Escape);
    check("escape ends it", tools.tool() == Tool::Select);

    // Zooming keeps the point under the cursor in place.
    QPointF at(300, 200);
    QPointF before = port.toWorld(at);
    ViewState start = port.state();
    QWheelEvent wheel(at, v.mapToGlobal(at), QPoint(), QPoint(0, 240),
                      Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase,
                      false);
    QApplication::sendEvent(&v, &wheel);
    check("zoom keeps the cursor's point",
          port.state().scale > start.scale &&
              gap(port.toWorld(at), before) < 1e-9);

    // Panning with the middle button moves the drawing with the mouse.
    QPointF w = port.toWorld({500, 300});
    mouse(&v, QEvent::MouseButtonPress, {500, 300}, Qt::MiddleButton,
          Qt::MiddleButton);
    mouse(&v, QEvent::MouseMove, {560, 340}, Qt::NoButton,
          Qt::MiddleButton);
    mouse(&v, QEvent::MouseButtonRelease, {560, 340}, Qt::MiddleButton,
          Qt::NoButton);
    check("pan", gap(port.toWorld({560, 340}), w) < 1e-9);

    // The view has its own history: pan, then zoom, are undone.
    port.undo();
    port.undo();
    check("view history", port.state() == start && port.canRedo());
    int lines = count(core, "line", false);
    check("view undo leaves the drawing", lines == 2);

    // The tree lists named features only, in creation order.
    core.run("feature.create",
             {{"type", "point"}, {"name", "P"}, {"params", {1, 1}}});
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
}

// Hover and selection.
void SelfTest::selection()
{
    port.set({{0, 0}, 10}, false);
    QLabel *hovered = nullptr;
    for (QLabel *l : window.findChildren<QLabel *>())
        if (l->text() == "Line1")
            hovered = l;
    mouse(&v, QEvent::MouseMove, port.toScreen({16, 8}) + QPointF(0, 3),
          Qt::NoButton, Qt::NoButton);
    for (QLabel *l : window.findChildren<QLabel *>())
        if (l->text() == "Line1")
            hovered = l;
    check("preselection named", hovered != nullptr);

    click(&v, port.toScreen({16, 8}) + QPointF(0, 3));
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
    click(&v, port.toScreen({40, 5}), Qt::ShiftModifier);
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
    tools.showSelection();
    check("zoom on selection", gap(port.state().center, {40, 0}) < 1e-9);
    port.set({{0, 0}, 10}, false);

    // The point command at a crossing: a point kept at the crossing.
    core.run("feature.create", {{"type", "line"}, {"name", "L3"},
                                {"refs", {{6, -5}, {6, 20}}}});
    core.setSelection({});
    window.toolAction(Tool::Point)->trigger();
    click(&v, port.toScreen({6, 3}) + QPointF(3, 2));
    const Shape *x = nullptr;
    for (const Shape &s : core.shapes())
        if (s.type == "point" && !s.anonymous && gap(s.a, {6, 3}) < 1e-9)
            x = &s;
    check("point at a crossing",
          x && x->data.value("anchors", json::array()).size() == 2);
    // On a circle: a point that stays on it.
    window.toolAction(Tool::Point)->trigger();
    click(&v, port.toScreen({40, 7}) + QPointF(2, 0));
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
    window.toolAction(Tool::Line)->trigger();
    std::size_t linesAfter = 0;
    for (const Shape &s : core.shapes())
        linesAfter += s.type == "line";
    check("a command consumes the selection",
          linesAfter == linesBefore + 1 && core.selection().empty() &&
              tools.tool() == Tool::Select);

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
}

// Constraints and annotations.
void SelfTest::notes()
{
    port.set({{115, 10}, 10}, false);
    core.setSelection({});
    window.toolAction(Tool::Line)->trigger();
    click(&v, port.toScreen({100, 0}));
    click(&v, port.toScreen({130, 6}));
    std::string q1;
    for (const Shape &s : core.shapes())
        if (s.type == "line")
            q1 = s.id; // the newest line
    // Horizontal: one click on the line.
    window.toolAction("tool:horizontal")->trigger();
    click(&v, port.toScreen({115, 3}) + QPointF(0, 2));
    const Shape *line = core.shape(q1);
    check("constraint from a click",
          count("horizontal") == 1 && line &&
              std::abs(line->a.y() - line->b.y()) < 1e-9 &&
              tools.tool() == Tool::Select);
    // Distance: two points, then a click that places its leader.
    window.toolAction("tool:distance")->trigger();
    click(&v, port.toScreen(core.shape(q1)->a));
    click(&v, port.toScreen(core.shape(q1)->b));
    check("waits for the leader", count("distance") == 0 &&
                                      window.statusPrompt().text().contains(
                                          "where it goes"));
    // While it is placed, the dimension it would make follows the
    // mouse, in blue.
    mouse(&v, QEvent::MouseMove, port.toScreen({115.3, 20.4}), Qt::NoButton,
          Qt::NoButton);
    {
        QImage img = v.grab().toImage();
        QPointF at = port.toScreen({108, 20.4});
        bool blue = false;
        for (int dy = -2; dy <= 2; ++dy) {
            QColor c = img.pixelColor(int(at.x()), int(at.y()) + dy);
            blue = blue || (c.blue() > 150 && c.red() < 120);
        }
        check("leader preview", blue);
    }
    // Shift snaps the leader as it snaps a point.
    click(&v, port.toScreen({115.3, 20.4}), Qt::ShiftModifier);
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
    click(&v, port.toScreen({midX, 20}) + QPointF(0, -9));
    check("select a note in the view",
          core.selection() == std::vector<std::string>{distId});
    // Fixed start: the line is fully constrained.
    core.setSelection({});
    std::string hId = newest("horizontal")->id;
    bool greenBefore = !core.groupFull(hId) && !core.groupFull(distId);
    window.toolAction("tool:fixed")->trigger();
    click(&v, port.toScreen(core.shape(q1)->a));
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
    click(&v, port.toScreen((line->a + line->b) / 2) + QPointF(0, 2));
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
    click(&v, port.toScreen({110, -20}));
    click(&v, port.toScreen({125, -25}));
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
    tools.askText = [] { return std::optional<QString>("hello"); };
    core.setSelection({});
    window.toolAction("tool:text")->trigger();
    click(&v, port.toScreen({100, 30}));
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
}

// Drag.
void SelfTest::drags()
{
    port.set({{300, 300}, 10}, false);
    window.toolAction(Tool::Line)->trigger(); // and back: Select
    key(&v, Qt::Key_Escape);
    core.setSelection({});
    core.run("feature.create", {{"type", "point"}, {"name", "D1"},
                                {"params", {300, 300}}});
    core.run("feature.create",
             {{"type", "line"}, {"name", "DL"}, {"refs", {"D1", {310, 300}}}});
    drag(port.toScreen({300, 300}), port.toScreen({302, 305}));
    const Shape *dl = shapeNamed("DL");
    check("drag a point, its line follows",
          dl && gap(dl->a, {302, 305}) < 1e-6 && gap(dl->b, {310, 300}) < 1e-6);
    core.run("edit.undo");
    dl = shapeNamed("DL");
    check("a drag is one undo step", dl && gap(dl->a, {300, 300}) < 1e-6);
    drag(port.toScreen({305, 300}), port.toScreen({305, 304}));
    dl = shapeNamed("DL");
    check("drag a line", dl && gap(dl->a, {300, 304}) < 1e-6 &&
                             gap(dl->b, {310, 304}) < 1e-6 &&
                             core.selection().empty());
}

// Box selection.
void SelfTest::boxSelection()
{
    auto picked = [&](const char *name) {
        const Shape *sh = shapeNamed(name);
        return sh && core.selected(sh->id);
    };
    // To the right, what is wholly inside: the line and its ends.
    drag(port.toScreen({298, 302}), port.toScreen({312, 306}));
    check("window selection", picked("DL") && picked("D1"));
    // To the left, what it touches: the line, not its far end.
    drag(port.toScreen({306, 306}), port.toScreen({304, 302}));
    check("crossing selection", picked("DL") && !picked("D1") &&
                                    core.selection().size() == 1);
    // With shift, added to the selection.
    mouse(&v, QEvent::MouseButtonPress, port.toScreen({298, 302}),
          Qt::LeftButton, Qt::LeftButton);
    mouse(&v, QEvent::MouseMove, port.toScreen({301, 306}), Qt::NoButton,
          Qt::LeftButton, Qt::ShiftModifier);
    mouse(&v, QEvent::MouseButtonRelease, port.toScreen({301, 306}),
          Qt::LeftButton, Qt::NoButton, Qt::ShiftModifier);
    check("box adds with shift", picked("DL") && picked("D1"));
    core.setSelection({});
}

// Notes dragged.
void SelfTest::noteDrags()
{
    core.run("feature.create", {{"type", "text"},
                                {"name", "Moved"},
                                {"props", {{"text", "drag me"},
                                           {"position", {300, 315}}}}});
    v.grab(); // the notes' places are found when drawn
    drag(port.toScreen({300, 315}), port.toScreen({304, 317}));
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
        drag(port.toScreen({305, 296}), port.toScreen({305, 294}));
        dd = shapeNamed("DD");
    }
    check("drag a leader",
          dd && dd->data["props"]["leader"] == json({305.0, 294.0}));
}

// Arcs, polylines and the geometric operations.
void SelfTest::operations()
{
    // @impl 0f87-6b19-fc44-7cc4
    core.run("document.new");
    port.set({{35, -15}, 5}, false);
    auto spot = [&](double x, double y) { return port.toScreen({x, y}); };
    // An arc: center, start, end, counterclockwise.
    window.toolAction(Tool::Arc)->trigger();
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
    window.toolAction(Tool::Polyline)->trigger();
    click(&v, spot(30, 0));
    click(&v, spot(40, 0));
    check("polyline preview", previewMoves(spot(42, 6), spot(38, 9)));
    click(&v, spot(40, 10));
    mouse(&v, QEvent::MouseButtonDblClick, spot(40, 10), Qt::LeftButton,
          Qt::LeftButton);
    mouse(&v, QEvent::MouseButtonRelease, spot(40, 10), Qt::LeftButton,
          Qt::NoButton);
    check("polyline", count(core, "line", false) == 2 &&
                          tools.tool() == Tool::Select);
    // A press dragged: the next element is an arc, tangent.
    window.toolAction(Tool::Polyline)->trigger();
    click(&v, spot(60, 0));
    mouse(&v, QEvent::MouseButtonPress, spot(70, 0), Qt::LeftButton,
          Qt::LeftButton);
    mouse(&v, QEvent::MouseMove, spot(73, 2), Qt::NoButton, Qt::LeftButton);
    mouse(&v, QEvent::MouseButtonRelease, spot(73, 2), Qt::LeftButton,
          Qt::NoButton);
    check("polyline arc preview", previewMoves(spot(74, 4), spot(76, 6)));
    click(&v, spot(75, 5));
    key(&v, Qt::Key_Return);
    check("polyline arc", count(core, "arc", false) == 2 &&
                              count(core, "tangent", false) == 1);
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
    int polyLines = count(core, "line", false);
    window.toolAction(Tool::Polyline)->trigger();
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
          count(core, "line", false) == polyLines + 2 &&
              endsAt(newestLine(), {90, 10}) &&
              !endsAt(newestLine(), {100, 30}));
    // Ended by a double click: its point is the last.
    polyLines = count(core, "line", false);
    window.toolAction(Tool::Polyline)->trigger();
    click(&v, spot(80, -50));
    click(&v, spot(90, -50));
    click(&v, spot(95, -45));
    mouse(&v, QEvent::MouseButtonDblClick, spot(95, -45), Qt::LeftButton,
          Qt::LeftButton);
    mouse(&v, QEvent::MouseButtonRelease, spot(95, -45), Qt::LeftButton,
          Qt::NoButton);
    check("polyline ended by a double click",
          count(core, "line", false) == polyLines + 2 &&
              endsAt(newestLine(), {95, -45}));
    // Split: the line, where to cut it, Enter.
    core.run("feature.create", {{"type", "line"},
                                {"name", "S"},
                                {"refs", {{0, -20}, {20, -20}}}});
    window.toolAction(Tool::Split)->trigger();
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
    window.toolAction(Tool::Cut)->trigger();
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
    window.toolAction(Tool::Relimit)->trigger();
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
    window.toolAction(Tool::Symmetry)->trigger();
    int lines = count(core, "line", false);
    click(&v, spot(10, -27));
    check("symmetry", count(core, "line", false) == lines + 1 &&
                          count(core, "symmetric", false) >= 1);
    window.findChild<QAction *>("keepSymmetric")->setChecked(false);
    // Duplicate: moved right and down, selected.
    core.setSelection({idOf("C.1")});
    lines = count(core, "line", false);
    window.findChild<QAction *>("duplicate")->trigger();
    const Shape *copy = nullptr;
    for (const std::string &id : core.selection())
        if (const Shape *s = core.shape(id); s && s->type == "line")
            copy = s;
    check("duplicate", count(core, "line", false) == lines + 1 && copy &&
                           copy->a.x() > shapeNamed("C.1")->a.x() &&
                           copy->a.y() < shapeNamed("C.1")->a.y());
}

// Shift kept on a curve: the end goes where the direction meets it.
void SelfTest::curveSnap()
{
    // @impl 0f87-6b1f-f1df-5886
    {
        port.set({{620, 600}, 10}, false);
        core.setSelection({});
        auto lineFrom = [&](QPointF from, QPointF to,
                            Qt::KeyboardModifiers mods) -> const Shape * {
            tools.setTool(Tool::Select);
            window.toolAction(Tool::Line)->trigger();
            click(&v, port.toScreen(from));
            click(&v, port.toScreen(to), mods);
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
        tools.setTool(Tool::Select);
        window.toolAction(Tool::Polyline)->trigger();
        click(&v, port.toScreen({610.3, 580.2}));
        click(&v, port.toScreen({619, 580.5}), Qt::ShiftModifier);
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
        tools.setTool(Tool::Select);
    }
}

// Arcs and polylines, a click at a time.
void SelfTest::curveTools()
{
    core.run("document.new", {{"unit", "mm"}});
    port.set({{50, 50}, 4});
    auto at = [&](double x, double y) { return port.toScreen({x, y}); };
    tools.setTool(Tool::Arc);
    click(&v, at(40, 40));
    click(&v, at(40, 40));
    check("an arc with no radius is not begun",
          tools.state().inputs.size() == 1);
    click(&v, at(60, 40));
    click(&v, at(40, 70));
    const Shape *arc = newest("arc");
    check("an arc: center, start, then the direction of its end",
          arc && std::abs(arc->radius - 20) < 0.5 &&
              gap(arc->a, {40, 40}) < 0.5);
    // Three segments, the last by a click on the start.
    tools.setTool(Tool::Polyline);
    const int before = count("line");
    click(&v, at(0, 0));
    click(&v, at(30, 0));
    click(&v, at(30, 20));
    click(&v, at(0, 0));
    check("a polyline closed by a click on its start",
          count("line") == before + 3);
    // Ended by Enter, the last element left open; an arc in it.
    tools.setTool(Tool::Polyline);
    const int arcs = count("arc");
    click(&v, at(70, 0));
    drag(at(90, 0), at(97, 0));
    click(&v, at(90, 20));
    key(&v, Qt::Key_Return);
    check("a polyline with an arc, ended by Enter",
          count("line") == before + 4 && count("arc") == arcs + 1);
    tools.setTool(Tool::Polyline);
    key(&v, Qt::Key_Return);
    check("Enter with nothing drawn leaves the tool",
          tools.tool() == Tool::Select);
}

// The features one click each, Enter, then what they are mirrored about.
void SelfTest::symmetryTool()
{
    core.run("document.new", {{"unit", "mm"}});
    port.set({{50, 50}, 4});
    auto at = [&](double x, double y) { return port.toScreen({x, y}); };
    core.run("feature.create", {{"type", "line"},
                                {"name", "Axis"},
                                {"refs", {{50, 0}, {50, 90}}}});
    core.run("feature.create", {{"type", "line"},
                                {"name", "One"},
                                {"refs", {{10, 20}, {30, 20}}}});
    core.run("feature.create", {{"type", "line"},
                                {"name", "Two"},
                                {"refs", {{10, 40}, {30, 40}}}});
    core.setSelection({});
    tools.setTool(Tool::Symmetry);
    click(&v, at(20, 20));
    click(&v, at(20, 40));
    click(&v, at(20, 40)); // no, not that one
    key(&v, Qt::Key_Return);
    click(&v, at(50, 60));
    const Shape *copy = newest("line");
    check("symmetry copies what was clicked, about a line",
          count("line") == 4 && copy && copy->id != idOf("Two") &&
              std::abs(std::max(copy->a.x(), copy->b.x()) - 90) < 0.5 &&
              std::abs(copy->a.y() - 20) < 0.5);
}
