// Walls and their openings.
#include "SelfTest.h"

#include "Styles.h"
#include "Symbols.h"
#include "Walls.h"

#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QImage>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QTableWidget>
#include <QTimer>

using json = nlohmann::json;

using testinput::click;
using testinput::mouse;

// Walls.
void SelfTest::walls()
{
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
        port.set({{0, 20}, 5}, false);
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
            return v.grab().toImage().pixelColor(port.toScreen(w).toPoint());
        };
        const QColor fill = Styles::current()
                                .of(Medium::Screen, Entity::Wall)
                                .fill;

        start("1 cm", "center", false);
        check("wall: asks for a width and a position", asked);
        check("wall: what is no width is refused", refused);
        check("wall: cancelled, Select stays",
              tools.tool() == Tool::Select && wallsMade().empty() &&
                  !window.findChild<QAction *>("wall")->isChecked());

        // The lines selected, at once.
        core.setSelection({across, up});
        start("1 cm", "center", true);
        check("wall: the lines selected become walls",
              wallsMade().size() == 2 && tools.tool() == Tool::Select);
        // Then by clicks, until Escape.
        core.setSelection({});
        start("10", "center", true);
        const bool waits = tools.tool() == Tool::Wall;
        click(&v, port.toScreen({0, 30}));
        const bool goesOn = tools.tool() == Tool::Wall;
        tools.setTool(Tool::Select);
        check("wall: a line clicked becomes one",
              waits && goesOn && wallsMade().size() == 3);
        mouse(&v, QEvent::MouseMove, port.toScreen({-60, 40}), Qt::NoButton,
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
            click(&v, port.toScreen(at));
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
                tools.setPluginTool(t);
        click(&v, port.toScreen({5, 30}));
        click(&v, port.toScreen({35, 30}));
        click(&v, port.toScreen({20, 40}));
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
}

// Openings.
void SelfTest::openings()
{
    {
        core.run("document.new", {{"unit", "mm"}});
        const std::string line =
            (*core.run("feature.create",
                       {{"type", "line"},
                        {"refs", {{0, 0}, {100, 0}}}}))["id"];
        core.run("geometry.wall", {{"ids", {line}}, {"width", 10}});
        core.setSelection({});
        port.set({{50, 0}, 6}, false);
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
            mouse(&v, QEvent::MouseMove, port.toScreen(w), Qt::NoButton,
                  Qt::NoButton);
        };
        auto near = [](QPointF a, double x, double y) {
            return std::hypot(a.x() - x, a.y() - y) < 1e-6;
        };
        check("opening: asks for a width; cancelled, Select stays",
              start("door", "20", false) &&
                  tools.tool() == Tool::Select && openings().empty());
        // A door, on the side of the mouse; shown before the click.
        start("door", "2 cm", true);
        over({30, 3});
        const QImage with = v.grab().toImage();
        over({30, 60});
        check("opening: shown where it would be",
              with.pixelColor(port.toScreen({30, 3}).toPoint()) !=
                  v.grab().toImage().pixelColor(
                      port.toScreen({30, 3}).toPoint()));
        click(&v, port.toScreen({30, 60}));
        check("opening: nothing off the walls",
              openings().empty() && tools.tool() == Tool::Door);
        click(&v, port.toScreen({30, 3}));
        check("opening: a door where clicked, the tool still on",
              openings().size() == 1 && tools.tool() == Tool::Door &&
                  openings()[0]->label() == "Door1" && wallAreas() == 2);
        std::vector<QPolygonF> drawn = walls::symbol(*openings()[0]);
        check("opening: its leaf and its arc, to that side",
              drawn.size() == 2 && near(drawn[0].back(), 20, 25) &&
                  near(drawn[1].back(), 40, 5));
        start("window", "20", true);
        click(&v, port.toScreen({75, -2}));
        tools.setTool(Tool::Select);
        check("opening: a window", openings().size() == 2 &&
                                       wallAreas() == 3 &&
                                       walls::symbol(*openings()[1]).size() ==
                                           3);
        over({50, 60});
        const QImage seen = v.grab().toImage();
        check("opening: the wall is open there",
              seen.pixelColor(port.toScreen({30, 3}).toPoint()) !=
                  seen.pixelColor(port.toScreen({50, 3}).toPoint()));

        // Selected in the gap, on the line, by the arc; not the wall.
        const std::string door = openings()[0]->id;
        for (QPointF at : {QPointF(30, 3), QPointF(30, 0),
                           QPointF(20 + 20 * std::sqrt(0.5),
                                   5 + 20 * std::sqrt(0.5))}) {
            core.setSelection({});
            click(&v, port.toScreen(at));
            check("opening: selected by a click",
                  core.selection() == std::vector<std::string>{door},
                  QString("%1,%2").arg(at.x()).arg(at.y()));
        }
        // Dragged along its wall.
        mouse(&v, QEvent::MouseButtonPress, port.toScreen({30, 3}),
              Qt::LeftButton, Qt::LeftButton);
        for (double x : {33.0, 36.0})
            mouse(&v, QEvent::MouseMove, port.toScreen({x, 9}), Qt::NoButton,
                  Qt::LeftButton);
        mouse(&v, QEvent::MouseButtonRelease, port.toScreen({36, 9}),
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
}
