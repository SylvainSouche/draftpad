#include "Settings.h"

#include "Palette.h"

#include <QCheckBox>
#include <QComboBox>
#include <QColorDialog>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>
#include <utility>

// @impl 0f87-6b1a-4b77-d8f3
ViewSettings::ViewSettings()
    : background(palette::background), frame(palette::frame)
{
}

ViewSettings &ViewSettings::current()
{
    static ViewSettings s;
    return s;
}

void ViewSettings::load()
{
    QSettings q;
    ViewSettings d;
    background = q.value("view/background", d.background).value<QColor>();
    frame = q.value("view/frame", d.frame).value<QColor>();
    grid = q.value("view/grid", d.grid).toBool();
    gridSpacing = std::clamp(q.value("view/gridSpacing", d.gridSpacing)
                                 .toInt(),
                             3, 60);
    dragDistance = std::clamp(q.value("view/dragDistance", d.dragDistance)
                                  .toInt(),
                              1, 40);
    // @impl 0f87-6b1a-783f-f0ed
    unit = q.value("drawing/unit", d.unit).toString();
    // @impl 0f87-6b1a-933d-d70d
    gpu = q.value("view/renderer", "cpu").toString() == "gpu";
    if (!metricUnits().contains(unit) && !imperialUnits().contains(unit))
        unit = d.unit;
}

const QStringList &metricUnits()
{
    static const QStringList units = {"mm", "cm", "m", "km"};
    return units;
}

const QStringList &imperialUnits()
{
    static const QStringList units = {"in", "ft", "yd"};
    return units;
}

bool isImperial(const QString &unit)
{
    return imperialUnits().contains(unit);
}

void ViewSettings::save() const
{
    QSettings q;
    q.setValue("view/background", background);
    q.setValue("view/frame", frame);
    q.setValue("view/grid", grid);
    q.setValue("view/gridSpacing", gridSpacing);
    q.setValue("view/dragDistance", dragDistance);
    q.setValue("drawing/unit", unit);
    q.setValue("view/renderer", gpu ? "gpu" : "cpu");
}

// @impl 0f87-6b20-1f08-9f13
namespace {
QString recentKey(Recent kind)
{
    return kind == Recent::Macros ? "macros/recent" : "files/recent";
}
} // namespace

QStringList recentFiles(Recent kind)
{
    QStringList v = QSettings().value(recentKey(kind)).toStringList();
    while (v.size() > kRecentFiles)
        v.removeLast();
    return v;
}

void addRecentFile(const QString &path, Recent kind)
{
    QString full = QFileInfo(path).absoluteFilePath();
    QStringList v = recentFiles(kind);
    v.removeAll(full);
    v.prepend(full);
    while (v.size() > kRecentFiles)
        v.removeLast();
    QSettings().setValue(recentKey(kind), v);
}

void forgetRecentFile(const QString &path, Recent kind)
{
    QStringList v = recentFiles(kind);
    v.removeAll(QFileInfo(path).absoluteFilePath());
    QSettings().setValue(recentKey(kind), v);
}

void clearRecentFiles(Recent kind) { QSettings().remove(recentKey(kind)); }

// @impl 0f87-6b1a-4b77-d8f3
// Metric drawings take the usual ISO 5455 scales; drawings in inches
// or feet the usual architectural and engineering ones.
std::vector<ScaleChoice> scalesFor(const QString &unit)
{
    std::vector<ScaleChoice> v;
    if (unit == "in" || unit == "ft") {
        for (int k : {4, 2})
            v.push_back({QString("%1:1").arg(k), double(k)});
        v.push_back({"1:1", 1});
        v.push_back({"1:2", 0.5});
        v.push_back({"1:4", 0.25});
        // Architectural: so many inches on paper to the foot.
        for (auto [label, inches] :
             {std::pair{"3\" = 1'", 3.0}, std::pair{"1 1/2\" = 1'", 1.5},
              std::pair{"1\" = 1'", 1.0}, std::pair{"3/4\" = 1'", 0.75},
              std::pair{"1/2\" = 1'", 0.5}, std::pair{"3/8\" = 1'", 0.375},
              std::pair{"1/4\" = 1'", 0.25}, std::pair{"1/8\" = 1'", 0.125},
              std::pair{"1/16\" = 1'", 0.0625}})
            v.push_back({label, inches / 12});
        // Engineering: an inch to so many feet.
        for (int feet : {10, 20, 50, 100})
            v.push_back({QString("1\" = %1'").arg(feet), 1.0 / (12 * feet)});
        return v;
    }
    for (int k : {10, 5, 2})
        v.push_back({QString("%1:1").arg(k), double(k)});
    std::vector<int> down = {1, 2, 5, 10, 20, 50, 100, 200, 500, 1000};
    if (unit == "m") // buildings and sites
        down.insert(down.end(), {2000, 5000, 10000});
    for (int k : down)
        v.push_back({QString("1:%1").arg(k), 1.0 / k});
    return v;
}

// @impl 0f87-6b1a-4b77-d8f3
bool editSettings(QWidget *parent)
{
    ViewSettings s = ViewSettings::current();
    QDialog dialog(parent);
    dialog.setObjectName("settings");
    dialog.setWindowTitle(QObject::tr("Settings"));
    auto *form = new QFormLayout;
    // A color: a button showing it, a click to choose another.
    std::vector<std::function<void()>> shows;
    auto colorButton = [&](QColor &color, const QString &title) {
        auto *b = new QPushButton;
        auto show = [b, &color] {
            b->setStyleSheet(QString("background: %1; min-width: 48px")
                                 .arg(color.name()));
        };
        show();
        shows.push_back(show);
        QObject::connect(b, &QPushButton::clicked, &dialog,
                         [&color, show, title, &dialog] {
                             QColor c = QColorDialog::getColor(
                                 color, &dialog, title);
                             if (c.isValid()) {
                                 color = c;
                                 show();
                             }
                         });
        return b;
    };
    form->addRow(QObject::tr("Background"),
                 colorButton(s.background, QObject::tr("Background")));
    form->addRow(QObject::tr("Origin and axes"),
                 colorButton(s.frame, QObject::tr("Origin and axes")));
    auto *grid = new QCheckBox(QObject::tr("Show the grid"));
    grid->setChecked(s.grid);
    form->addRow(QObject::tr("Grid"), grid);
    auto *spacing = new QSpinBox;
    spacing->setRange(3, 60);
    spacing->setSuffix(QObject::tr(" px"));
    spacing->setValue(s.gridSpacing);
    spacing->setToolTip(QObject::tr("The grid's finest lines are at least "
                                    "this far apart; the grid adapts "
                                    "to the zoom"));
    form->addRow(QObject::tr("Grid spacing, at least"), spacing);
    auto *drag = new QSpinBox;
    drag->setRange(1, 40);
    drag->setSuffix(QObject::tr(" px"));
    drag->setValue(s.dragDistance);
    drag->setToolTip(QObject::tr("A press moved further than this is a "
                                 "drag, not a click"));
    form->addRow(QObject::tr("Drag sensitivity"), drag);
    // @impl 0f87-6b1a-933d-d70d
    auto *renderer = new QComboBox;
    renderer->setObjectName("renderer");
    renderer->addItems({QObject::tr("CPU (QPainter, raster)"),
                        QObject::tr("GPU (QPainter, OpenGL)")});
    renderer->setCurrentIndex(s.gpu ? 1 : 0);
    renderer->setToolTip(QObject::tr("What draws the view; the CPU is used "
                                     "where OpenGL is not available"));
    form->addRow(QObject::tr("Drawing"), renderer);
    // @impl 0f87-6b1a-783f-f0ed
    // New drawings: the unit system, then a unit of it. Changing the
    // system takes its usual unit, mm or in.
    auto *system = new QComboBox;
    system->setObjectName("unitSystem");
    system->addItems({QObject::tr("Metric (SI)"), QObject::tr("Imperial")});
    auto *unit = new QComboBox;
    unit->setObjectName("unit");
    unit->setToolTip(QObject::tr("The length unit of new drawings; the "
                                 "status bar changes the open one's"));
    auto showUnit = [system, unit](const QString &u) {
        const bool imperial = isImperial(u);
        QSignalBlocker block(system);
        system->setCurrentIndex(imperial ? 1 : 0);
        unit->clear();
        unit->addItems(imperial ? imperialUnits() : metricUnits());
        unit->setCurrentText(u);
    };
    showUnit(s.unit);
    QObject::connect(system, &QComboBox::currentIndexChanged, &dialog,
                     [showUnit](int i) { showUnit(i == 1 ? "in" : "mm"); });
    form->addRow(QObject::tr("Unit system of new drawings"), system);
    form->addRow(QObject::tr("Length unit of new drawings"), unit);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok |
                                         QDialogButtonBox::Cancel |
                                         QDialogButtonBox::RestoreDefaults);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog,
                     &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog,
                     &QDialog::reject);
    QObject::connect(buttons->button(QDialogButtonBox::RestoreDefaults),
                     &QPushButton::clicked, &dialog, [&] {
                         ViewSettings d;
                         s.background = d.background;
                         s.frame = d.frame;
                         grid->setChecked(d.grid);
                         spacing->setValue(d.gridSpacing);
                         drag->setValue(d.dragDistance);
                         showUnit(d.unit);
                         renderer->setCurrentIndex(d.gpu ? 1 : 0);
                         for (auto &show : shows)
                             show();
                     });
    auto *v = new QVBoxLayout(&dialog);
    v->addLayout(form);
    v->addWidget(buttons);
    if (dialog.exec() == QDialog::Rejected)
        return false;
    s.grid = grid->isChecked();
    s.gridSpacing = spacing->value();
    s.dragDistance = drag->value();
    s.unit = unit->currentText();
    s.gpu = renderer->currentIndex() == 1;
    ViewSettings::current() = s;
    s.save();
    return true;
}
