// The self test's run, and what its topics share.
#include "SelfTest.h"

#include <QApplication>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>

#include <cstdio>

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
