// The view: its scale, its aids, its styles and its icons.
#include "SelfTest.h"

#include <cmath>

#include "GpuSurface.h"
#include "Graphics.h"
#include "Icons.h"
#include "Palette.h"
#include "Settings.h"
#include "Styles.h"
#include "Symbols.h"

#include <QAction>
#include <QApplication>
#include <QColorDialog>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QImage>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSettings>
#include <QTabWidget>
#include <QTableWidget>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>

using json = nlohmann::json;

using testinput::click;
using testinput::mouse;

// Rulers and the axis overlay.
void SelfTest::overlay()
{
    auto guides = [&] { return count("guide"); };
    int g0 = guides();
    // From the top ruler: a horizontal guide where it is dropped; shift
    // snaps it.
    QPointF drop = port.toScreen({305.3, 296.4});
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
    drag(port.toScreen({305, 290}), port.toScreen({308, 291}));
    vg = core.shape(vgId);
    check("drag a guide", vg && std::abs(vg->position - 308) < 1e-6);
    core.run("edit.undo");
    // @impl 0f87-6b1a-7566-cd71
    // While it moves, its coordinate shows beside it; shift snaps it.
    {
        QPointF from = port.toScreen({305, 290});
        mouse(&v, QEvent::MouseButtonPress, from, Qt::LeftButton,
              Qt::LeftButton);
        mouse(&v, QEvent::MouseMove, port.toScreen({306.2, 290}),
              Qt::NoButton, Qt::LeftButton);
        QString free = tools.guideValueText();
        mouse(&v, QEvent::MouseMove, port.toScreen({308.4, 291}),
              Qt::NoButton, Qt::LeftButton, Qt::ShiftModifier);
        QString snapped = tools.guideValueText();
        mouse(&v, QEvent::MouseButtonRelease, port.toScreen({308.4, 291}),
              Qt::LeftButton, Qt::NoButton, Qt::ShiftModifier);
        vg = core.shape(vgId);
        check("guide coordinate shown while dragged",
              free.startsWith("x = 306.") && snapped.startsWith("x = 308") &&
                  snapped.endsWith(core.unit()),
              free + " / " + snapped);
        check("guide drag snaps with shift",
              vg && std::abs(vg->position - 308) < 1e-9 &&
                  tools.guideValueText().isEmpty());
        core.run("edit.undo");
        mouse(&v, QEvent::MouseButtonPress, QPointF(drop.x(), 10),
              Qt::LeftButton, Qt::LeftButton);
        mouse(&v, QEvent::MouseMove, port.toScreen({305, 296.4}),
              Qt::NoButton, Qt::LeftButton);
        QString dropping = tools.guideValueText();
        mouse(&v, QEvent::MouseMove, QPointF(drop.x(), 10), Qt::NoButton,
              Qt::LeftButton);
        mouse(&v, QEvent::MouseButtonRelease, QPointF(drop.x(), 10),
              Qt::LeftButton, Qt::NoButton);
        check("guide coordinate shown while dropped",
              dropping.startsWith("y = 296."), dropping);
    }
    // The overlay's x axis, taken by the angle tool.
    QPointF xAxis(marks::kRuler + 34 + 20, v.height() - 34);
    window.toolAction("tool:angle")->trigger();
    click(&v, xAxis);
    click(&v, port.toScreen({305, 304}));
    click(&v, port.toScreen({320, 310}));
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
}

// Scale and settings.
void SelfTest::scaleAndSettings()
{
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
    check("scale chosen", half && port.ratioText() == "1:2");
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
        const ViewState was = port.state();
        // A pixel of the grabbed view, at a screen place (in device
        // pixels: on a Retina screen the image has twice as many).
        auto pixel = [](const QImage &img, QPointF at) {
            const qreal r = img.devicePixelRatio();
            return img.pixelColor(int(std::floor(at.x() * r)),
                                  int(at.y() * r));
        };
        auto gridAt = [&](QPointF world) {
            return pixel(v.grab().toImage(), port.toScreen(world));
        };
        const QColor back = ViewSettings::current().background;
        port.set({{0, 0}, 10}, false); // y -15.5: between grid rows
        bool line = gridAt({10, -15.5}) != back;
        port.set({{0.5, 0}, 10}, false); // half a step: the line moves
        QPointF old = port.toScreen({10.5, -15.5}); // where it was on screen
        QImage moved = v.grab().toImage();
        bool follows =
            pixel(moved, old) == back && gridAt({10, -15.5}) != back;
        v.update(); // a repaint for a mouse move: the same grid
        bool kept = gridAt({10, -15.5}) != back;
        check("grid kept, and follows the view", line && follows && kept);
        port.set(was, false);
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
            port.set({{0, 0}, 10}, false);
            QApplication::processEvents(); // the GPU draws the new view
            QImage onGpu = v.grab().toImage();
            v.setRenderer(Viewer::Renderer::Cpu);
            QImage onCpu = v.grab().toImage();
            QPointF o = port.toScreen({10, -15.5});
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
}

// The view toolbar.
void SelfTest::viewToolbar()
{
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
              v.rect().contains(port.toScreen({710, 700}).toPoint()) &&
                  !v.rect().contains(port.toScreen({90000, 90000}).toPoint()));
        check("undo view change: back",
              (act("undoView")->trigger(),
               !v.rect().contains(port.toScreen({710, 700}).toPoint()) ||
                   act("redoView")->isEnabled()));
        act("redoView")->trigger();
        // The hidden world: only the hidden, tinted, to select there.
        QPoint empty = port.toScreen({710, 730}).toPoint();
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
}

// Icons: disabled ones drawn whole, in gray.
void SelfTest::icons()
{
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
        // Drawn once: the tree asks for one a row, at each change.
        const auto drawn = [](const char *name, IconStyle style) {
            return dpIcon(name, style).cacheKey();
        };
        check("icons: each drawn once",
              drawn("line", IconStyle::Geometry) ==
                      drawn("line", IconStyle::Geometry) &&
                  drawn("line", IconStyle::Geometry) !=
                      drawn("line", IconStyle::Over) &&
                  drawn("line", IconStyle::Geometry) !=
                      drawn("arc", IconStyle::Geometry));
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
}

// The default styles, for the screen and for print.
void SelfTest::styles()
{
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
        port.set({{0, 5}, 5}, false);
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
                during = across(seen(), port.toScreen({-20, 0}), blue);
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
        int onScreen = across(view, port.toScreen({-20, 0}), blue);
        int printed = across(paper, onPage({-20, 0}), red);
        check("styles: the screen's, in pixels", onScreen >= 4 && onScreen <= 6,
              QString::number(onScreen));
        check("styles: print's, in millimeters", // 2 mm are 5.7 points
              printed >= 5 && printed <= 7, QString::number(printed));
        check("styles: each medium its own",
              across(view, port.toScreen({-20, 0}), red) == 0 &&
                  across(paper, onPage({-20, 0}), blue) == 0);
        const QColor green(0, 0xa0, 0);
        check("styles: a feature's own graphics win",
              across(view, port.toScreen({-20, -10}), green) >= 1 &&
                  across(view, port.toScreen({-20, -10}), blue) == 0 &&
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
        const QPoint label = port.toScreen({0, 12}).toPoint();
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
        const QPoint at = port.toScreen({20, 25}).toPoint();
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
}

void SelfTest::viewGesture()
{
    const auto left = Qt::LeftButton, middle = Qt::MiddleButton;
    tools.setTool(Tool::Select);
    port.set(ViewState{});
    const ViewState start = port.state();
    const QPointF a(300, 300);
    // The middle button pans.
    mouse(&v, QEvent::MouseButtonPress, a, middle, middle);
    mouse(&v, QEvent::MouseMove, a + QPointF(40, 0), Qt::NoButton, middle);
    check("the middle button pans",
          std::abs(port.state().center.x() - start.center.x() +
                   40 / start.scale) < 1e-9 &&
              port.scale() == start.scale);
    // With the left one, it zooms about where that went down.
    const QPointF b = a + QPointF(40, 0), held = port.toWorld(b);
    mouse(&v, QEvent::MouseButtonPress, b, left, middle | left);
    mouse(&v, QEvent::MouseMove, b - QPointF(0, 60), Qt::NoButton,
          middle | left);
    const QPointF now = port.toWorld(b);
    check("the left button held with it zooms, about where it went down",
          port.scale() != start.scale &&
              std::hypot(now.x() - held.x(), now.y() - held.y()) < 1e-6);
    // Released, it pans again; the whole is one step of the history.
    mouse(&v, QEvent::MouseButtonRelease, b - QPointF(0, 60), left, middle);
    const double zoomed = port.scale();
    const ViewState before = port.state();
    mouse(&v, QEvent::MouseMove, b, Qt::NoButton, middle);
    check("released, it pans again",
          port.scale() == zoomed && !(port.state() == before));
    mouse(&v, QEvent::MouseButtonRelease, b, middle, Qt::NoButton);
    port.undo();
    check("a pan and zoom is one step of the view's history",
          port.state() == start);
    // During a drag of the left button, the middle one is nothing.
    mouse(&v, QEvent::MouseButtonPress, QPointF(20, 20) + a, left, left);
    mouse(&v, QEvent::MouseMove, QPointF(60, 60) + a, Qt::NoButton, left);
    mouse(&v, QEvent::MouseButtonPress, QPointF(60, 60) + a, middle,
          middle | left);
    mouse(&v, QEvent::MouseMove, QPointF(90, 90) + a, Qt::NoButton,
          middle | left);
    check("no view gesture under a left drag", port.state() == start);
    mouse(&v, QEvent::MouseButtonRelease, QPointF(90, 90) + a, middle, left);
    mouse(&v, QEvent::MouseButtonRelease, QPointF(90, 90) + a, left,
          Qt::NoButton);
    core.setSelection({});
}
