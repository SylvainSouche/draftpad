// The Settings dialog: how the view looks and answers, and the units of
// new drawings.
#include "Settings.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>

namespace {

/// A color: a button showing it, a click to choose another.
class ColorButton : public QPushButton {
public:
    ColorButton(const QColor &color, const QString &title)
    {
        setColor(color);
        connect(this, &QPushButton::clicked, this, [this, title] {
            const QColor c = QColorDialog::getColor(color_, window(), title);
            if (c.isValid())
                setColor(c);
        });
    }
    const QColor &color() const { return color_; }
    void setColor(const QColor &color)
    {
        color_ = color;
        setStyleSheet(QString("background: %1; min-width: 48px")
                          .arg(color.name()));
    }

private:
    QColor color_;
};

// @impl 0f87-6b1a-4b77-d8f3
class SettingsDialog : public QDialog {
public:
    SettingsDialog(QWidget *parent, const ViewSettings &s);
    /// What the fields say.
    ViewSettings settings() const;

private:
    void fill(const ViewSettings &s);
    void showUnit(const QString &unit);
    void addView(QFormLayout *form);
    void addUnits(QFormLayout *form);

    ColorButton *background_, *frame_;
    QCheckBox *grid_ = new QCheckBox(QObject::tr("Show the grid"));
    QSpinBox *spacing_ = new QSpinBox, *drag_ = new QSpinBox;
    QComboBox *renderer_ = new QComboBox;
    QComboBox *system_ = new QComboBox, *unit_ = new QComboBox;
};

SettingsDialog::SettingsDialog(QWidget *parent, const ViewSettings &s)
    : QDialog(parent),
      background_(new ColorButton(s.background, QObject::tr("Background"))),
      frame_(new ColorButton(s.frame, QObject::tr("Origin and axes")))
{
    setObjectName("settings");
    setWindowTitle(QObject::tr("Settings"));
    auto *form = new QFormLayout;
    addView(form);
    addUnits(form);
    fill(s);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok |
                                         QDialogButtonBox::Cancel |
                                         QDialogButtonBox::RestoreDefaults);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(buttons->button(QDialogButtonBox::RestoreDefaults),
            &QPushButton::clicked, this, [this] { fill(ViewSettings()); });
    auto *v = new QVBoxLayout(this);
    v->addLayout(form);
    v->addWidget(buttons);
}

void SettingsDialog::addView(QFormLayout *form)
{
    form->addRow(QObject::tr("Background"), background_);
    form->addRow(QObject::tr("Origin and axes"), frame_);
    form->addRow(QObject::tr("Grid"), grid_);
    spacing_->setRange(3, 60);
    spacing_->setSuffix(QObject::tr(" px"));
    spacing_->setToolTip(QObject::tr("The grid's finest lines are at least "
                                     "this far apart; the grid adapts "
                                     "to the zoom"));
    form->addRow(QObject::tr("Grid spacing, at least"), spacing_);
    drag_->setRange(1, 40);
    drag_->setSuffix(QObject::tr(" px"));
    drag_->setToolTip(QObject::tr("A press moved further than this is a "
                                  "drag, not a click"));
    form->addRow(QObject::tr("Drag sensitivity"), drag_);
    // @impl 0f87-6b1a-933d-d70d
    renderer_->setObjectName("renderer");
    renderer_->addItems({QObject::tr("CPU (QPainter, raster)"),
                         QObject::tr("GPU (QPainter, OpenGL)")});
    renderer_->setToolTip(QObject::tr("What draws the view; the CPU is used "
                                      "where OpenGL is not available"));
    form->addRow(QObject::tr("Drawing"), renderer_);
}

// @impl 0f87-6b1a-783f-f0ed
// New drawings: the unit system, then a unit of it. Changing the system
// takes its usual unit, mm or in.
void SettingsDialog::addUnits(QFormLayout *form)
{
    system_->setObjectName("unitSystem");
    system_->addItems({QObject::tr("Metric (SI)"), QObject::tr("Imperial")});
    unit_->setObjectName("unit");
    unit_->setToolTip(QObject::tr("The length unit of new drawings; the "
                                  "status bar changes the open one's"));
    connect(system_, &QComboBox::currentIndexChanged, this,
            [this](int i) { showUnit(i == 1 ? "in" : "mm"); });
    form->addRow(QObject::tr("Unit system of new drawings"), system_);
    form->addRow(QObject::tr("Length unit of new drawings"), unit_);
}

void SettingsDialog::showUnit(const QString &unit)
{
    const bool imperial = isImperial(unit);
    const QSignalBlocker block(system_);
    system_->setCurrentIndex(imperial ? 1 : 0);
    unit_->clear();
    unit_->addItems(imperial ? imperialUnits() : metricUnits());
    unit_->setCurrentText(unit);
}

void SettingsDialog::fill(const ViewSettings &s)
{
    background_->setColor(s.background);
    frame_->setColor(s.frame);
    grid_->setChecked(s.grid);
    spacing_->setValue(s.gridSpacing);
    drag_->setValue(s.dragDistance);
    renderer_->setCurrentIndex(s.gpu ? 1 : 0);
    showUnit(s.unit);
}

ViewSettings SettingsDialog::settings() const
{
    ViewSettings s = ViewSettings::current();
    s.background = background_->color();
    s.frame = frame_->color();
    s.grid = grid_->isChecked();
    s.gridSpacing = spacing_->value();
    s.dragDistance = drag_->value();
    s.unit = unit_->currentText();
    s.gpu = renderer_->currentIndex() == 1;
    return s;
}

} // namespace

// @impl 0f87-6b1a-4b77-d8f3
bool editSettings(QWidget *parent)
{
    SettingsDialog dialog(parent, ViewSettings::current());
    if (dialog.exec() == QDialog::Rejected)
        return false;
    ViewSettings::current() = dialog.settings();
    ViewSettings::current().save();
    return true;
}
