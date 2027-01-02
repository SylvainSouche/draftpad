// The self test's run, and what its topics share.
#include "SelfTest.h"

#include <dp/Session.h>

#include <QApplication>
#include <QElapsedTimer>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>

#include <algorithm>
#include <cstdio>
#include <vector>

using testinput::mouse;

SelfTest::SelfTest(MainWindow &w, Core &c)
    : window(w), core(c), v(w.viewer()), port(w.port()), tools(w.tools()),
      tree(w.tree()), params(w.params())
{
}

int SelfTest::run()
{
    window.resize(1000, 700);
    QApplication::processEvents();
    commands();
    selection();
    notes();
    drags();
    boxSelection();
    noteDrags();
    inputReplaced();
    overlay();
    frame();
    tabs();
    operations();
    deletionPanel();
    scaleAndSettings();
    viewToolbar();
    viewGesture();
    icons();
    attributes();
    curveSnap();
    symbols();
    values();
    cellEditing();
    lineDistance();
    styles();
    walls();
    openings();
    printing();
    everyNote();
    oddNotes();
    curveTools();
    symmetryTool();
    scripts();
    windowCommands();
    windowLeases();
    std::printf("%d failed\n", failures);
    return failures ? 1 : 0;
}

int SelfTest::changeTime(const QString &file)
{
    window.resize(1000, 700);
    check("change time: opened", window.openFile(file));
    core.run("feature.create", {{"type", "point"}, {"name", "Probe"}});
    QApplication::processEvents();
    // The same change by the core alone, then through the window, which
    // shows it: lists the features, fills the tree, draws.
    std::vector<double> alone, shown;
    for (int i = 0; i < 7 && failures == 0; ++i) {
        QElapsedTimer t;
        t.start();
        core.session().execute(
            "feature.set", {{"id", "Probe"}, {"params", {-100 - i, 0}}});
        alone.push_back(double(t.nsecsElapsed()) / 1e6);
        t.start();
        core.run("feature.set",
                 {{"id", "Probe"}, {"params", {-200 - i, 0}}});
        v.repaint();
        QApplication::processEvents();
        shown.push_back(double(t.nsecsElapsed()) / 1e6);
    }
    std::sort(alone.begin(), alone.end());
    std::sort(shown.begin(), shown.end());
    if (failures == 0) {
        const double limit = 8;
        const double a = alone[alone.size() / 2], s = shown[shown.size() / 2];
        const QString times =
            QString("%1 features, %2 ms in the core, %3 ms in the window")
                .arg(core.shapes().size())
                .arg(a, 0, 'f', 0)
                .arg(s, 0, 'f', 0);
        std::printf("%s\n", qPrintable(times));
        check("change time: a few times the core's", s < limit * a, times);
    }
    return failures ? 1 : 0;
}

void SelfTest::check(const char *name, bool ok, const QString &why)
{
    std::printf("%s %s%s\n", ok ? "PASS" : "FAIL", name,
                ok || why.isEmpty() ? "" : qPrintable(": " + why));
    std::fflush(stdout);
    failures += ok ? 0 : 1;
}

void SelfTest::drag(QPointF from, QPointF to)
{
    mouse(&v, QEvent::MouseButtonPress, from, Qt::LeftButton,
          Qt::LeftButton);
    for (int i = 1; i <= 4; ++i)
        mouse(&v, QEvent::MouseMove, from + (to - from) * (i / 4.0),
              Qt::NoButton, Qt::LeftButton);
    mouse(&v, QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton);
}

int SelfTest::count(const char *type) const
{
    return count(core, type, true) + count(core, type, false);
}

int SelfTest::count(const Core &core, const char *type, bool anonymous)
{
    int n = 0;
    for (const Shape &s : core.shapes())
        n += s.type == type && s.anonymous == anonymous;
    return n;
}

const Shape *SelfTest::newest(const char *type) const
{
    const Shape *found = nullptr;
    for (const Shape &s : core.shapes())
        if (s.type == type)
            found = &s;
    return found;
}

const Shape *SelfTest::shapeNamed(const char *name) const
{
    for (const Shape &s : core.shapes())
        if (s.name == name)
            return &s;
    return nullptr;
}

std::string SelfTest::idOf(const char *name) const
{
    const Shape *s = shapeNamed(name);
    return s ? s->id : std::string();
}

std::vector<QTreeWidgetItem *> SelfTest::treeItems(QTreeWidget &tree)
{
    std::vector<QTreeWidgetItem *> v;
    for (QTreeWidgetItemIterator it(&tree); *it; ++it)
        if ((*it)->data(0, Qt::UserRole + 2).toString().isEmpty())
            v.push_back(*it);
    return v;
}
