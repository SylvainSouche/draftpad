/// @file MainWindow.h
/// The main window: menus, toolbars, the feature tree and parameter
/// editor on the left, the viewer, and the status bar.
#pragma once

#include "Viewer.h"

#include <QMainWindow>

#include <map>

class QAction;
class QLabel;
class QTableWidget;
class QTreeWidget;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(Core &core, QWidget *parent = nullptr);

    Viewer &viewer() { return *viewer_; }
    QTreeWidget &tree() { return *tree_; }
    QTableWidget &params() { return *params_; }
    QAction *toolAction(Viewer::Tool t) { return tools_.at(t); }
    QLabel &statusPrompt() { return *prompt_; }

    /// Opens a drawing file, after asking about unsaved changes.
    bool openFile(const QString &path);
    /// Saves, as a path if given.
    bool saveFile(const QString &path = QString());

protected:
    void closeEvent(QCloseEvent *) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void buildMenus();
    void refresh();
    void showParams();
    void updateStatus();
    /// Whether the user lets unsaved changes go (saving them if asked).
    bool letGo();

    Core &core_;
    Viewer *viewer_;
    QTreeWidget *tree_;
    QTableWidget *params_;
    QLabel *feedback_, *hovered_, *prompt_, *position_, *units_, *scale_;
    std::map<Viewer::Tool, QAction *> tools_;
    QAction *undo_ = nullptr, *redo_ = nullptr, *save_ = nullptr;
    QAction *undoView_ = nullptr, *redoView_ = nullptr;
};
