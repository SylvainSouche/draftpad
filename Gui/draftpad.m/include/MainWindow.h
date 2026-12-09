/// @file MainWindow.h
/// The main window: menus, toolbars, the feature tree and parameter
/// editor on the left, the viewer, and the status bar.
#pragma once

#include "Viewer.h"

#include <QMainWindow>

#include <functional>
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
    /// The action of a tool by its key ("point", "tool:distance").
    QAction *toolAction(const QString &key) { return keyed_.at(key); }
    /// The context menu of a feature.
    class QMenu *contextMenu(const std::string &id);
    QLabel &statusPrompt() { return *prompt_; }
    QLabel &statusFeedback() { return *feedback_; }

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
    /// A parameter edited in the parameter editor.
    void paramEdited(class QTableWidgetItem *item);
    /// Deletes the selection, asking about what depends on it.
    void deleteSelection();
    void syncTreeSelection();
    void updateStatus();
    /// Whether the user lets unsaved changes go (saving them if asked).
    bool letGo();

    Core &core_;
    Viewer *viewer_;
    QTreeWidget *tree_;
    QTableWidget *params_;
    QLabel *feedback_, *hovered_, *prompt_, *position_, *units_, *scale_;
    std::map<Viewer::Tool, QAction *> tools_;
    std::map<QString, QAction *> keyed_;
    /// What a double click on a toolbar button starts, kept on.
    std::map<QObject *, std::function<void()>> keepOn_;
    QAction *undo_ = nullptr, *redo_ = nullptr, *save_ = nullptr;
    QAction *undoView_ = nullptr, *redoView_ = nullptr;
    QAction *cut_ = nullptr, *copy_ = nullptr, *paste_ = nullptr;
    QAction *delete_ = nullptr, *zoomSel_ = nullptr;
    bool syncing_ = false; ///< tree or editor being filled by code
};
