/// @file SelfTest.h
/// draftpad --selftest: drives the window as a user would, headless
/// (QT_QPA_PLATFORM=offscreen), and prints one PASS or FAIL per check.
#pragma once

#include "MainWindow.h"
#include "TestInput.h"

#include <QPointF>
#include <QString>

#include <string>
#include <vector>

/// The checks, one function per topic, on the same window: each starts
/// from the drawing the one before left. A new topic is declared here, and
/// called by run().
class SelfTest {
public:
    SelfTest(MainWindow &window, Core &core);
    /// Runs the checks; returns the process exit code (1 if any failed).
    int run();
    /// Opens a large drawing and times one change to it, which may take the
    /// window a few times what it takes the core, on a slow machine too.
    /// Returns the process exit code.
    int changeTime(const QString &file);

private:
    void commands();
    void selection();
    void notes();
    void everyNote();
    void oddNotes();
    void drags();
    void boxSelection();
    void noteDrags();
    void inputReplaced();
    void overlay();
    void frame();
    void tabs();
    void operations();
    void deletionPanel();
    void scaleAndSettings();
    void viewToolbar();
    void viewGesture();
    void icons();
    void attributes();
    void curveSnap();
    void curveTools();
    void symmetryTool();
    void symbols();
    void values();
    void cellEditing();
    void lineDistance();
    void styles();
    void walls();
    void openings();
    void printing();
    void scripts();
    void windowCommands();
    void windowLeases();

    void check(const char *name, bool ok, const QString &why = QString());

    /// A drag of the left button in the view, in a few moves.
    void drag(QPointF from, QPointF to);

    // What the drawing holds.
    /// The features of a type, all, or those named or not.
    int count(const char *type) const;
    static int count(const Core &core, const char *type, bool anonymous);
    /// The last feature made of a type, or null.
    const Shape *newest(const char *type) const;
    const Shape *shapeNamed(const char *name) const;
    /// The id of a name, empty if there is none.
    std::string idOf(const char *name) const;
    /// The feature rows of a tree, in order, without its folders.
    static std::vector<QTreeWidgetItem *> treeItems(QTreeWidget &tree);

    MainWindow &window;
    Core &core;
    Viewer &v;
    ViewPort &port;
    ToolController &tools;
    QTreeWidget &tree;
    ParamPanel &params;
    int failures = 0;
};
