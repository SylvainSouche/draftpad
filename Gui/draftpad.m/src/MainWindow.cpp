#include "MainWindow.h"

#include <dp/Units.h>

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCloseEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QSplitter>
#include <QStatusBar>
#include <QTableWidget>
#include <QToolBar>
#include <QTreeWidget>

#include <algorithm>
#include <cmath>

using json = nlohmann::json;

namespace {

QString valueText(const json &v)
{
    if (v.is_number_float())
        return QString::number(v.get<double>(), 'g', 10);
    if (v.is_string())
        return QString::fromStdString(v.get<std::string>());
    return QString::fromStdString(v.dump());
}

} // namespace

MainWindow::MainWindow(Core &core, QWidget *parent)
    : QMainWindow(parent), core_(core)
{
    viewer_ = new Viewer(core_, this);

    // @impl 0f87-6b19-a995-59a9
    // The left pane: the feature tree, the parameter editor below it.
    tree_ = new QTreeWidget;
    tree_->setHeaderLabels({tr("Feature"), tr("Type")});
    tree_->setRootIsDecorated(false);
    tree_->setSelectionMode(QAbstractItemView::SingleSelection);
    params_ = new QTableWidget(0, 2);
    params_->setHorizontalHeaderLabels({tr("Parameter"), tr("Value")});
    params_->horizontalHeader()->setStretchLastSection(true);
    params_->verticalHeader()->hide();
    params_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    auto *left = new QSplitter(Qt::Vertical);
    left->addWidget(tree_);
    left->addWidget(params_);
    left->setStretchFactor(0, 3);
    left->setStretchFactor(1, 2);
    auto *split = new QSplitter;
    split->addWidget(left);
    split->addWidget(viewer_);
    split->setStretchFactor(1, 1);
    split->setSizes({240, 800});
    setCentralWidget(split);

    // @impl 0f87-6b19-a995-59a9
    // The status bar, left to right: feedback, what is under the mouse,
    // the command's message, the mouse position, scale, units.
    feedback_ = new QLabel;
    hovered_ = new QLabel;
    prompt_ = new QLabel;
    position_ = new QLabel;
    units_ = new QLabel;
    scale_ = new QLabel;
    position_->setMinimumWidth(160);
    statusBar()->addWidget(feedback_, 2);
    statusBar()->addWidget(hovered_, 1);
    statusBar()->addWidget(prompt_, 3);
    statusBar()->addPermanentWidget(position_);
    statusBar()->addPermanentWidget(scale_);
    statusBar()->addPermanentWidget(units_);

    buildMenus();

    connect(&core_, &Core::changed, this, &MainWindow::refresh);
    connect(&core_, &Core::failed, this, [this](const QString &m) {
        feedback_->setText(m);
    });
    connect(viewer_, &Viewer::hovered, hovered_, &QLabel::setText);
    connect(viewer_, &Viewer::moved, this, [this](QPointF w) {
        // As many decimals as a pixel is worth.
        int d = std::clamp(int(std::ceil(-std::log10(
                               1 / viewer_->view().scale))), 0, 6);
        position_->setText(QString("x %1  y %2")
                               .arg(w.x(), 0, 'f', d)
                               .arg(w.y(), 0, 'f', d));
    });
    connect(viewer_, &Viewer::prompt, prompt_, &QLabel::setText);
    connect(viewer_, &Viewer::viewChanged, this, &MainWindow::updateStatus);
    connect(viewer_, &Viewer::toolChanged, this, [this] {
        for (auto &[t, a] : tools_)
            a->setChecked(t == viewer_->tool());
    });
    connect(tree_, &QTreeWidget::itemSelectionChanged, this,
            &MainWindow::showParams);
    resize(1200, 800);
    refresh();
}

void MainWindow::buildMenus()
{
    // @impl 0f87-6b19-a995-59a9
    QMenu *file = menuBar()->addMenu(tr("&File"));
    file->addAction(tr("&New"), QKeySequence::New, this, [this] {
        if (letGo())
            core_.run("document.new");
    });
    file->addAction(tr("&Open..."), QKeySequence::Open, this, [this] {
        QString path = QFileDialog::getOpenFileName(
            this, tr("Open a drawing"), QString(),
            tr("Drawings (*.json);;All files (*)"));
        if (!path.isEmpty())
            openFile(path);
    });
    save_ = file->addAction(tr("&Save"), QKeySequence::Save, this,
                            [this] { saveFile(); });
    file->addAction(tr("Save &As..."), QKeySequence::SaveAs, this, [this] {
        QString path = QFileDialog::getSaveFileName(
            this, tr("Save the drawing as"), core_.path(),
            tr("Drawings (*.json)"));
        if (!path.isEmpty())
            saveFile(path);
    });
    file->addAction(tr("&Close"), QKeySequence::Close, this, [this] {
        if (letGo())
            core_.run("document.close");
    });
    file->addSeparator();
    file->addAction(tr("E&xit"), QKeySequence::Quit, this,
                    [this] { close(); });

    QMenu *edit = menuBar()->addMenu(tr("&Edit"));
    undo_ = edit->addAction(tr("&Undo"), QKeySequence::Undo, this,
                            [this] { core_.run("edit.undo"); });
    undo_->setObjectName("undo");
    redo_ = edit->addAction(tr("&Redo"), QKeySequence::Redo, this,
                            [this] { core_.run("edit.redo"); });
    edit->addSeparator();
    for (auto [name, key] : {std::pair{tr("Cu&t"), QKeySequence::Cut},
                             std::pair{tr("&Copy"), QKeySequence::Copy},
                             std::pair{tr("&Paste"), QKeySequence::Paste}})
        edit->addAction(name, key)->setEnabled(false); // with selection

    QMenu *view = menuBar()->addMenu(tr("&View"));
    view->addAction(tr("&Reframe"), QKeySequence(Qt::Key_F), viewer_,
                    [this] { viewer_->reframe(); });
    view->addAction(tr("&Zoom on Selection"))->setEnabled(false);
    view->addSeparator();
    undoView_ = view->addAction(tr("Undo &View Change"),
                                QKeySequence(Qt::ALT | Qt::Key_Left),
                                viewer_, [this] { viewer_->undoView(); });
    redoView_ = view->addAction(tr("Redo View C&hange"),
                                QKeySequence(Qt::ALT | Qt::Key_Right),
                                viewer_, [this] { viewer_->redoView(); });
    view->addSeparator();
    view->addAction(tr("&Scale..."))->setEnabled(false);
    view->addAction(tr("&Units..."), this, [this] {
        QStringList units;
        for (const char *u : {"mm", "cm", "m", "in", "ft"})
            if (dp::isLengthUnit(u))
                units << u;
        bool ok = false;
        QString u = QInputDialog::getItem(
            this, tr("Units"), tr("Length unit of the drawing:"), units,
            std::max<qsizetype>(0, units.indexOf(core_.unit())), false, &ok);
        if (ok)
            core_.run("document.setUnit", {{"unit", u.toStdString()}});
    });
    view->addAction(tr("Se&ttings..."))->setEnabled(false);

    // @impl 0f87-6b19-a995-dd7a
    // The feature toolbar, and the Geometry menu with the same
    // commands: a click runs one once, a double click keeps it on.
    QMenu *geometry = menuBar()->addMenu(tr("&Geometry"));
    QToolBar *features = addToolBar(tr("Features"));
    features->setObjectName("features");
    auto *group = new QActionGroup(this);
    group->setExclusionPolicy(QActionGroup::ExclusionPolicy::None);
    for (auto [tool, name] :
         {std::pair{Viewer::Tool::Point, tr("Point")},
          std::pair{Viewer::Tool::Line, tr("Line")},
          std::pair{Viewer::Tool::Circle, tr("Circle")}}) {
        QAction *a = new QAction(name, this);
        a->setCheckable(true);
        a->setToolTip(name + tr(": click once for one, twice to keep "
                                "it on (Escape ends)"));
        connect(a, &QAction::triggered, this, [this, tool] {
            viewer_->setTool(tool, false);
            viewer_->setFocus();
        });
        group->addAction(a);
        features->addAction(a);
        geometry->addAction(a);
        features->widgetForAction(a)->installEventFilter(this);
        tools_[tool] = a;
    }
    menuBar()->addMenu(tr("&Constraints"))->setEnabled(false);
    menuBar()->addMenu(tr("&Annotations"))->setEnabled(false);
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::MouseButtonDblClick)
        for (auto &[tool, a] : tools_)
            if (watched == findChild<QToolBar *>("features")
                               ->widgetForAction(a)) {
                viewer_->setTool(tool, true);
                viewer_->setFocus();
                return true;
            }
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::refresh()
{
    // The tree, in creation order; anonymous features are not in it.
    std::string current;
    if (auto *item = tree_->currentItem())
        current = item->data(0, Qt::UserRole).toString().toStdString();
    tree_->clear();
    for (const Shape &s : core_.shapes()) {
        if (s.anonymous)
            continue;
        auto *item = new QTreeWidgetItem(
            {s.name.isEmpty() ? QString::fromStdString(s.id) : s.name,
             s.type});
        item->setData(0, Qt::UserRole, QString::fromStdString(s.id));
        if (!s.active) {
            item->setForeground(0, Qt::gray);
            item->setForeground(1, Qt::gray);
        }
        if (s.construction) {
            QFont f = item->font(0);
            f.setItalic(true);
            item->setFont(0, f);
        }
        tree_->addTopLevelItem(item);
        if (s.id == current)
            tree_->setCurrentItem(item);
    }
    tree_->resizeColumnToContents(0);
    showParams();
    undo_->setEnabled(core_.canUndo());
    redo_->setEnabled(core_.canRedo());
    QString name = core_.path().isEmpty()
                       ? tr("Untitled")
                       : QFileInfo(core_.path()).fileName();
    setWindowTitle(name + "[*] - draftpad");
    setWindowModified(core_.modified());
    updateStatus();
}

// @impl 0f87-6b19-a995-59a9
void MainWindow::showParams()
{
    params_->setRowCount(0);
    auto *item = tree_->currentItem();
    if (!item)
        return;
    const Shape *s =
        core_.shape(item->data(0, Qt::UserRole).toString().toStdString());
    if (!s)
        return;
    auto row = [this](const QString &k, const QString &v) {
        int r = params_->rowCount();
        params_->insertRow(r);
        params_->setItem(r, 0, new QTableWidgetItem(k));
        params_->setItem(r, 1, new QTableWidgetItem(v));
    };
    const json &f = s->data;
    const json &names = f.value("paramNames", json::array());
    const json &values = f.value("params", json::array());
    for (std::size_t i = 0; i < values.size(); ++i)
        row(i < names.size() ? valueText(names[i]) : QString::number(i),
            valueText(values[i]));
    for (const auto &[k, v] : f.value("props", json::object()).items())
        row(QString::fromStdString(k), valueText(v));
    // What a feature is built on shows through its vertices.
    for (const auto &[k, v] : f.value("vertices", json::object()).items())
        if (k != "middle")
            row(QString::fromStdString(k),
                valueText(v[0]) + ", " + valueText(v[1]));
    if (f.contains("measure"))
        row(tr("measure"), valueText(f["measure"]));
    if (f.contains("state"))
        row(tr("state"), valueText(f["state"]));
}

void MainWindow::updateStatus()
{
    units_->setText(tr("Units: %1").arg(core_.unit()));
    scale_->setText(tr("Scale %1").arg(viewer_->scaleText()));
    undoView_->setEnabled(viewer_->canUndoView());
    redoView_->setEnabled(viewer_->canRedoView());
}

bool MainWindow::openFile(const QString &path)
{
    if (!letGo())
        return false;
    if (!core_.run("document.open", {{"path", path.toStdString()}}))
        return false;
    viewer_->reframe();
    return true;
}

bool MainWindow::saveFile(const QString &path)
{
    if (path.isEmpty() && core_.path().isEmpty()) {
        QString chosen = QFileDialog::getSaveFileName(
            this, tr("Save the drawing as"), QString(),
            tr("Drawings (*.json)"));
        return !chosen.isEmpty() && saveFile(chosen);
    }
    json p = json::object();
    if (!path.isEmpty())
        p["path"] = path.toStdString();
    if (!core_.run("document.save", p))
        return false;
    feedback_->setText(tr("Saved %1").arg(core_.path()));
    return true;
}

bool MainWindow::letGo()
{
    if (!core_.modified())
        return true;
    auto answer = QMessageBox::question(
        this, tr("Unsaved changes"),
        tr("The drawing has changes that are not saved. Save them?"),
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
    if (answer == QMessageBox::Save)
        return saveFile();
    return answer == QMessageBox::Discard;
}

void MainWindow::closeEvent(QCloseEvent *e)
{
    if (letGo())
        e->accept();
    else
        e->ignore();
}
