/// @file MainWindow.h
/// The main window: menus, toolbars, on the left the feature tree and
/// the Layers pane over the parameter editor, the viewer with the
/// drawing's tabs below it, and the status bar.
#pragma once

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
class QTableWidget;
class QTreeWidget;
class QTreeWidgetItem;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(Core &core, QWidget *parent = nullptr);

    Viewer &viewer() { return *viewer_; }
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
    QTableWidget &params() { return *params_; }
    QAction *toolAction(Viewer::Tool t) { return tools_.at(t); }
    /// The action of a tool by its key ("point", "tool:distance").
    QAction *toolAction(const QString &key) { return keyed_.at(key); }
    /// The context menu of a feature.
    class QMenu *contextMenu(const std::string &id);
    /// Lets the user click a new input for the selected feature's
    /// input at this index, in the view (a double click on its row).
    void replaceInput(int index);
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

    /// Called with the new attribute dialog before it shows (the self
    /// test fills it in and closes it).
    std::function<void(class QDialog &)> attributeDialogShown;
    /// Likewise with the symbol chooser.
    std::function<void(class QDialog &)> symbolChooserShown;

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
    void buildMenus();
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
    void showParams();
    /// A parameter edited in the parameter editor.
    void paramEdited(class QTableWidgetItem *item);
    // @impl 0f87-6b22-88ef-7110
    /// The Wall command: asks for a width and a side, then makes walls of
    /// the lines selected, or of those clicked until Escape.
    void startWalls();
    // @impl 0f87-6b23-d30e-854b
    /// Opening, Door or Window: asks for a width, then puts one in each
    /// wall clicked until Escape.
    void startOpenings(Viewer::Tool tool, const std::string &kind);
    /// Sets an opening's "kind", "from", "hinge" or "swing"; measured
    /// from the wall's other end, it stays where it is.
    void setOpening(const std::string &id, const std::string &key,
                    const std::string &value);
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
    /// Makes a view tell when a cell's editor applies what was typed:
    /// the editor is still at work on the cell, which must stay.
    void watchEdits(class QAbstractItemView *view);
    /// Whether an editor of the view is applying what was typed: its
    /// rebuild is then put off until the editor has closed.
    bool putOff(class QAbstractItemView *view, void (MainWindow::*rebuild)());
    /// Fills the tree: the frame, then a folder per tab, a folder per
    /// layer in it, its features in them.
    void fillTree();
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
    Viewer *viewer_;
    QTreeWidget *tree_, *layers_ = nullptr;
    QTabWidget *leftTabs_ = nullptr;
    QTabBar *sheets_ = nullptr;
    /// The tree's folders the user closed ("tab:<id>", "layer:<id>").
    std::set<QString> collapsed_;
    /// The features the user opened in the tree, to see their
    /// attributes.
    std::set<std::string> opened_;
    /// An attribute's value as shown: a length with the drawing's unit,
    /// an angle in degrees, a boolean yes or no.
    QString attributeText(const nlohmann::json &attribute) const;
    /// The features the editor's Graphics rows change.
    nlohmann::json styled_ = nlohmann::json::array();
    /// Adds the Graphics rows for features, all geometry or guides.
    void graphicsRows(const std::vector<const Shape *> &shapes);
    /// Adds the Attributes rows of a feature.
    void attributeRows(const Shape &s);
    /// Asks for a new attribute of the selected feature, and adds it.
    void addAttribute();
    /// The attribute of the editor's current row, empty if none.
    QString currentAttribute() const;
    /// The marker annotation of the first feature the Graphics rows
    /// change, an object (empty if none).
    nlohmann::json currentAnnotation() const;
    /// Sets the marker annotation of those features; null removes it.
    void setAnnotation(const nlohmann::json &annotation);
    /// Asks for their marker symbol, and draws them so.
    void chooseMarker();
    /// Asks for their annotation's symbol: for a new annotation, with
    /// the usual offset and size.
    void chooseAnnotation(bool fresh);
    QTableWidget *params_;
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
    std::map<Viewer::Tool, QAction *> tools_;
    std::map<QString, QAction *> keyed_;
    /// What a double click on a toolbar button starts, kept on.
    std::map<QObject *, std::function<void()>> keepOn_;
    QAction *undo_ = nullptr, *redo_ = nullptr;
    QAction *undoView_ = nullptr, *redoView_ = nullptr;
    QAction *cut_ = nullptr, *copy_ = nullptr, *paste_ = nullptr;
    QAction *delete_ = nullptr, *zoomSel_ = nullptr;
    QAction *hideShow_ = nullptr;
    QAction *duplicate_ = nullptr;
    bool syncing_ = false; ///< tree or editor being filled by code
    class QAbstractItemView *editing_ = nullptr; ///< see watchEdits
    bool replacing_ = false; ///< the viewer's picker is replaceInput's
};
