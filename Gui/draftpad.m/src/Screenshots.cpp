// The images of the README, of a sample drawing.
#include "Screenshots.h"

#include "MainWindow.h"
#include "TestInput.h"
#include "Graphics.h"
#include "Icons.h"
#include "Symbols.h"

#include <dp/Symbol.h>

#include <QApplication>
#include <QDialog>
#include <QDir>
#include <QImage>
#include <QPainter>
#include <QPushButton>
#include <QTableWidget>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>

using json = nlohmann::json;

using testinput::click;
using testinput::key;
using testinput::mouse;

// @impl 0f87-6b19-eaa1-5c6d
int takeScreenshots(MainWindow &window, Core &core, const QString &dir,
                    const QString &file)
{
    window.resize(1100, 720);
    QApplication::processEvents();
    if (!window.openFile(file))
        return 1;
    Viewer &v = window.viewer();
    ViewPort &port = window.port();
    ToolController &tools = window.tools();
    tools.showAll();
    port.zoomAt(port.toScreen({60, 20}), 0.9, false);
    auto at = [&](double x, double y) { return port.toScreen({x, y}); };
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
    QPointF r(marks::kRuler / 2, at(0, 20).y());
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
        window.params().symbolChooserShown = [&](QDialog &d) {
            QTimer::singleShot(0, &d, [&] {
                ok = save(d, "chooser.png") && ok;
                d.reject();
            });
        };
        window.findChild<QToolButton *>("annotationButton")->click();
        window.params().symbolChooserShown = nullptr;
    }
    return ok ? 0 : 1;
}
