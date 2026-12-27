/// @file MainWindow.h
/// The main window: menus, toolbars, on the left the feature tree and
/// the Layers pane over the parameter editor, the viewer with the
/// drawing's tabs below it, and the status bar.
#pragma once

#include "Icons.h"
#include "ParamPanel.h"
#include "Settings.h"
#include "Viewer.h"

#include <QMainWindow>
#include <QPageLayout>

#include <nlohmann/json.hpp>

#include <functional>
#include <map>
#include <optional>
#include <set>

class QAction;
class QPagedPaintDevice;
class QPageSize;
class QLabel;
class QTabBar;
class QTabWidget;
class QToolBar;
class QMenu;
class QIcon;
class QTreeWidget;
class QTreeWidgetItem;

/// The window: puts its parts together and runs the menus.
class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(Core &core, QWidget *parent = nullptr);

    /// The view, its state, and the controller between the two and the
    /// core.
    Viewer &viewer() { return *viewer_; }
    ViewPort &port() { return *port_; }
    ToolController &tools() { return *tools_; }
    QTreeWidget &tree() { return *tree_; }
    /// The Layers pane: the active tab's layers, top first.
    QTreeWidget &layers() { return *layers_; }
    /// The drawing's tabs, below the viewer.
    QTabBar &sheets() { return *sheets_; }
    /// The left pane's tabs: the feature tree, the Layers pane.
    QTabWidget &leftTabs() { return *leftTabs_; }
    /// The context menus of a tab and of a layer.
    class QMenu *tabMenu(const std::string &tab);
    class QMenu *layerMenu(const std::string &layer);
    /// A tab's or layer's name as shown: the default ones translated.
    static QString displayName(const QString &name);
    ParamPanel &params() { return *params_; }
    QAction *toolAction(Tool t) { return actions_.at(t); }
    /// The action of a tool by its key ("point", "tool:distance").
    QAction *toolAction(const QString &key) { return keyed_.at(key); }
    /// The context menu of a feature.
    class QMenu *contextMenu(const std::string &id);
    QLabel &statusPrompt() { return *prompt_; }
    QLabel &statusFeedback() { return *feedback_; }
    class QToolButton &scaleButton() { return *scale_; }
    /// The units button of the status bar: system and length unit.
    class QToolButton &unitsButton() { return *units_; }

    /// What to do with the features that depend on what is deleted:
    /// Cancel, Reassign (the deletion panel) or Cascade. Asks the user
    /// unless set (the self test sets it).
    enum class DeletionChoice { Cancel, Reassign, Cascade };
    std::function<DeletionChoice(const nlohmann::json &conflicts)>
        askDeletion;

    /// Opens a drawing file, after asking about unsaved changes.
    bool openFile(const QString &path);
    /// Saves, as a path if given.
    bool saveFile(const QString &path = QString());
    // @impl 0f87-6b20-2726-41f3
    /// Draws the drawing on a printer or a PDF writer: fitted to the
    /// page, or at a scale (paper to real size); constraints drawn as
    /// annotations if asked.
    bool printTo(QPagedPaintDevice &device, std::optional<double> ratio,
                 bool constraints = false);
    /// Writes the drawing to a PDF of one page at a scale.
    bool exportPdf(const QString &path, const QPageSize &size,
                   QPageLayout::Orientation orientation, double ratio,
                   bool constraints = false);
    /// Called with the Print dialog before it shows (the self test).
    std::function<void(class QDialog &)> printDialogShown;
    /// When set, called in place of the system's print dialog (the self
    /// test sends the print to a PDF); false cancels.
    std::function<bool(class QPrinter &)> askPrinter;
    /// Called with the Export PDF dialog before it shows (the self test
    /// fills it in and closes it).
    std::function<void(class QDialog &)> pdfDialogShown;

    // @impl 0f87-6b29-60dd-3a93
    /// Records what the user changes, until stopMacro.
    void startMacro();
    /// Writes the macro recorded to a file, and ends the recording; if it
    /// cannot be written, the recording goes on.
    bool stopMacro(const QString &path);
    /// Runs a macro file on the drawing, as one undo step.
    bool runMacro(const QString &path);
    /// When set, called in place of the file dialog of Stop Recording
    /// (the self test); an empty path cancels.
    std::function<QString()> askMacroPath;

protected:
    void closeEvent(QCloseEvent *) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    // The window's parts (MainWindow.cpp).
    void buildPanes();
    void buildStatusBar();
    void connectTools();
    void connectTree();
    /// Shows which tool is active, on its button.
    void showTool();
    // The menus and toolbars (Menus.cpp).
    void buildMenus();
    void buildFileMenu(QToolBar &bar);
    void buildEditMenu(QToolBar &bar);
    void buildViewMenu();
    void buildShowing(QMenu &view, QToolBar &bar);
    void buildSelectTool();
    void buildGeometryMenu();
    void buildWallTools(QToolBar &bar, QMenu &menu);
    void buildPluginMenu(const std::string &group, const QString &menuName,
                         const QString &barName);
    void buildHelpMenu();
    /// Adds a tool to a toolbar and a menu: start is called with whether
    /// it is kept on, which a double click on the button asks.
    QAction *addToolAction(QToolBar &bar, QMenu &menu, const QString &key,
                           const QString &name, const QIcon &icon,
                           const QString &tip,
                           std::function<void(bool)> start);
    /// Runs a command that makes features, and selects them.
    void runAndSelect(const std::string &command,
                      const nlohmann::json &params);
    /// File > Print: the print dialog, then the drawing fitted.
    void printDrawing();
    /// File > Export PDF: paper, orientation, scale and file asked.
    void askExportPdf();
    /// Fills a menu with the recent files of a kind each time it shows;
    /// one whose file is gone leaves the list when chosen.
    void fillRecent(class QMenu *menu, Recent kind, const QString &none,
                    std::function<bool(const QString &)> open);
    // The Macro menu (Macros.cpp).
    void buildMacroMenu();
    void showRecording();
    /// Macro > Stop Recording: asks for the file. Whether it ended.
    bool askStopMacro();
    /// Tells of a macro that could not be saved or run.
    void macroProblem(const QString &title, const QString &why);
    /// Whether the user lets a macro being recorded go, if there is one
    /// (saving it if asked).
    bool letMacroGo();
    void refresh();
    // @impl 0f87-6b22-88ef-7110
    /// The Wall command: asks for a width and a side, then makes walls of
    /// the lines selected, or of those clicked until Escape.
    void startWalls(Tool tool);
    // @impl 0f87-6b23-d30e-854b
    /// Opening, Door or Window: asks for a width, then puts one in each
    /// wall clicked until Escape.
    void startOpenings(Tool tool);
    /// Deletes the selection, asking about what depends on it.
    void deleteSelection();
    /// Runs a deleting command (feature.delete, edit.cut, tab.delete,
    /// layer.delete), asking about what depends on what it deletes;
    /// done runs once it is deleted, which with the deletion panel is
    /// later.
    void runDeletion(const std::string &command, nlohmann::json params,
                     std::function<void()> done = {});
    // The drawing's tabs and the Layers pane (Layers.cpp).
    QWidget *buildSheets();
    QWidget *buildLayers();
    void refreshSheets();
    void refreshLayers();
    /// Fills the tree: the frame, then a folder per tab, a folder per
    /// layer in it, its features in them.
    void fillTree();
    /// The parts of fillTree: a folder; the tabs' and layers' folders,
    /// the layers' by id; a layer's folder of constraints or of
    /// annotations; a feature's row.
    QTreeWidgetItem *addFolder(QTreeWidgetItem *parent, const QString &name,
                               const QString &key, const char *icon,
                               IconStyle style);
    std::map<std::string, QTreeWidgetItem *> addLayerFolders();
    QTreeWidgetItem *addRoleFolder(QTreeWidgetItem *layer, const Shape &s);
    void addFeature(QTreeWidgetItem *parent, const Shape &s);
    /// Edits a tab's name in place, on the tab bar.
    void renameSheet(int index);
    void addLayer();
    void deleteLayer(const std::string &layer);
    void deleteTab(const std::string &tab);
    void syncTreeSelection();
    void updateStatus();
    /// Whether the user lets unsaved changes go (saving them if asked).
    bool letGo();

    Core &core_;
    ViewPort *port_;
    ToolController *tools_;
    Viewer *viewer_;
    QTreeWidget *tree_, *layers_ = nullptr;
    QTabWidget *leftTabs_ = nullptr;
    QTabBar *sheets_ = nullptr;
    /// The tree's folders the user closed ("tab:<id>", "layer:<id>").
    std::set<QString> collapsed_;
    /// The features the user opened in the tree, to see their
    /// attributes.
    std::set<std::string> opened_;
    ParamPanel *params_;
    class WatchedDelegate *layerEdits_ = nullptr;
    QLabel *feedback_, *hovered_, *prompt_, *position_;
    QLabel *recording_; ///< Shows while a macro is recorded.
    QAction *record_ = nullptr, *discardMacro_ = nullptr;
    class QToolButton *units_;
    /// The scale, and a menu of the unit's usual scales.
    class QToolButton *scale_;
    void fillScales();
    void applyRenderer();
    void fillUnits();
    void setUnit(const QString &unit);
    std::map<Tool, QAction *> actions_;
    std::map<QString, QAction *> keyed_;
    /// What a double click on a toolbar button starts, kept on.
    std::map<QObject *, std::function<void()>> keepOn_;
    QMenu *edit_ = nullptr;
    QAction *undo_ = nullptr, *redo_ = nullptr;
    QAction *undoView_ = nullptr, *redoView_ = nullptr;
    QAction *cut_ = nullptr, *copy_ = nullptr, *paste_ = nullptr;
    QAction *delete_ = nullptr, *zoomSel_ = nullptr;
    QAction *hideShow_ = nullptr;
    QAction *duplicate_ = nullptr;
    bool syncing_ = false; ///< tree or editor being filled by code
};
