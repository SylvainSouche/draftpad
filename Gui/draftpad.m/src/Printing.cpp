// Printing and PDF export: the drawing on paper, in the print styles
// (black on white unless changed), without what only helps on the
// screen.
#include "MainWindow.h"
#include "Settings.h"
#include "Viewer.h"

#include <dp/Units.h>

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPageLayout>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QPrintDialog>
#include <QPrinter>
#include <QPushButton>
#include <QSettings>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>
#include <set>
#include <string>
#include <utility>

namespace {

/// The font of a page: as big, in points, as the view's in pixels.
QFont pageFont(const QWidget &view)
{
    QFont font = view.font();
    font.setPixelSize(std::max(QFontInfo(view.font()).pixelSize(), 6));
    return font;
}

// @impl 0f87-6b20-2f1d-2aeb
/// The page of the Export PDF dialog, to scale: white on gray, its
/// margins dashed, the drawing on it as the PDF will have it.
class PagePreview : public QWidget {
public:
    PagePreview(Viewer &viewer, std::function<QPageLayout()> layout,
                std::function<std::optional<double>()> ratio,
                std::function<bool()> constraints)
        : viewer_(viewer), layout_(std::move(layout)),
          ratio_(std::move(ratio)), constraints_(std::move(constraints))
    {
        setMinimumSize(380, 320);
    }
    QSize sizeHint() const override { return {480, 400}; }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(rect(), QColor(150, 150, 150));
        const QPageLayout layout = layout_();
        const QSizeF full = layout.fullRect(QPageLayout::Point).size();
        const QRectF paint = layout.paintRect(QPageLayout::Point);
        const double k = std::min((width() - 16) / full.width(),
                                  (height() - 16) / full.height());
        const QPointF o((width() - full.width() * k) / 2,
                        (height() - full.height() * k) / 2);
        p.fillRect(QRectF(o + QPointF(3, 3), full * k), QColor(90, 90, 90));
        p.fillRect(QRectF(o, full * k), Qt::white);
        p.setPen(QPen(QColor(190, 190, 190), 1, Qt::DashLine));
        p.drawRect(QRectF(o + paint.topLeft() * k, paint.size() * k));
        p.translate(o + paint.topLeft() * k);
        p.scale(k, k);
        p.setFont(pageFont(viewer_));
        viewer_.paintPage(p, paint.size(), ratio_(), constraints_());
    }

private:
    Viewer &viewer_;
    std::function<QPageLayout()> layout_;
    std::function<std::optional<double>()> ratio_;
    std::function<bool()> constraints_;
};

// @impl 0f87-6b20-3048-c670
/// Whether constraints are printed, as annotations, or not: remembered.
QComboBox *constraintsChoice()
{
    auto *c = new QComboBox;
    c->setObjectName("constraints");
    c->addItem(QObject::tr("Printed as annotations"), true);
    c->addItem(QObject::tr("Not printed (annotations only)"), false);
    c->setCurrentIndex(
        QSettings().value("print/constraints", true).toBool() ? 0 : 1);
    return c;
}

bool constraintsChosen(const QComboBox *c)
{
    return c->currentData().toBool();
}

void rememberConstraints(bool printed)
{
    QSettings().setValue("print/constraints", printed);
}

/// Landscape for a drawing wider than tall.
QPageLayout::Orientation orientationFor(const std::optional<QRectF> &box)
{
    return box && box->height() > box->width() ? QPageLayout::Portrait
                                               : QPageLayout::Landscape;
}

/// The page's orientation, the drawing's to begin with.
QComboBox *orientationChoice(const std::optional<QRectF> &box)
{
    auto *c = new QComboBox;
    c->setObjectName("orientation");
    c->addItem(QObject::tr("Landscape"), int(QPageLayout::Landscape));
    c->addItem(QObject::tr("Portrait"), int(QPageLayout::Portrait));
    c->setCurrentIndex(c->findData(int(orientationFor(box))));
    return c;
}

// @impl 0f87-6b20-2f1d-2aeb
/// Asks for the paper, the scale and the file of a PDF, showing the page
/// as it will be and saying whether the drawing fits.
class PdfDialog : public QDialog {
public:
    PdfDialog(QWidget *parent, const Core &core, Viewer &viewer);

    QPageLayout pageLayout() const;
    double ratio() const { return scale_->currentData().toDouble(); }
    bool withConstraints() const { return constraintsChosen(constraints_); }
    /// The file, a PDF unless said otherwise.
    QString path() const;

private:
    void fillChoices(const Core &core);
    QLayout *fileRow();
    QLayout *makeForm();
    /// The largest scale at which the drawing fits, the smallest if none.
    void chooseScale();
    bool fitsAt(double ratio) const;
    /// Says how large the page and the drawing on it are.
    void describe();

    Viewer &viewer_;
    double mmPerUnit_;
    QComboBox *paper_ = new QComboBox, *scale_ = new QComboBox;
    QComboBox *constraints_ = constraintsChoice();
    /// The drawing's, in its units; with the constraints or not.
    std::optional<QRectF> box_;
    QComboBox *orientation_;
    QLabel *fits_ = new QLabel;
    QLineEdit *path_ = new QLineEdit;
    PagePreview *preview_;
};

PdfDialog::PdfDialog(QWidget *parent, const Core &core, Viewer &viewer)
    : QDialog(parent), viewer_(viewer), mmPerUnit_(core.mmPerUnit()),
      box_(viewer.drawingExtent(withConstraints())),
      orientation_(orientationChoice(box_))
{
    setWindowTitle(tr("Export PDF"));
    fillChoices(core);
    preview_ = new PagePreview(
        viewer_, [this] { return pageLayout(); },
        [this] { return std::optional<double>(ratio()); },
        [this] { return withConstraints(); });
    preview_->setObjectName("pagePreview");
    auto *row = new QHBoxLayout;
    row->addWidget(preview_, 1);
    row->addLayout(makeForm());
    auto *buttons =
        new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("Export"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto *layout = new QVBoxLayout(this);
    layout->addLayout(row, 1);
    layout->addWidget(buttons);
    resize(900, 460);

    auto refit = [this] {
        chooseScale();
        describe();
    };
    refit();
    connect(paper_, &QComboBox::currentIndexChanged, this, refit);
    connect(orientation_, &QComboBox::currentIndexChanged, this, refit);
    connect(scale_, &QComboBox::currentIndexChanged, this,
            [this] { describe(); });
    connect(constraints_, &QComboBox::currentIndexChanged, this,
            [this, refit] {
                box_ = viewer_.drawingExtent(withConstraints());
                refit();
            });
}

void PdfDialog::fillChoices(const Core &core)
{
    paper_->setObjectName("paper");
    for (QPageSize::PageSizeId id :
         {QPageSize::A4, QPageSize::A3, QPageSize::A2, QPageSize::A1,
          QPageSize::A0, QPageSize::A5, QPageSize::Letter, QPageSize::Legal,
          QPageSize::Tabloid, QPageSize::Ledger})
        paper_->addItem(QPageSize::name(id), int(id));
    scale_->setObjectName("scale");
    for (const ScaleChoice &c : scalesFor(core.unit()))
        scale_->addItem(c.label, c.ratio);
    path_->setObjectName("pdfPath");
    const QFileInfo drawing(core.path());
    path_->setText(QDir::toNativeSeparators(
        core.path().isEmpty()
            ? QDir::home().filePath(tr("drawing") + ".pdf")
            : drawing.dir().filePath(drawing.completeBaseName() + ".pdf")));
}

QLayout *PdfDialog::fileRow()
{
    auto *browse = new QPushButton(tr("Browse..."));
    connect(browse, &QPushButton::clicked, this, [this] {
        const QString chosen = QFileDialog::getSaveFileName(
            this, tr("Export PDF"), path_->text(), tr("PDF (*.pdf)"));
        if (!chosen.isEmpty())
            path_->setText(QDir::toNativeSeparators(chosen));
    });
    auto *row = new QHBoxLayout;
    row->addWidget(path_, 1);
    row->addWidget(browse);
    return row;
}

QLayout *PdfDialog::makeForm()
{
    fits_->setObjectName("fits");
    fits_->setWordWrap(true);
    fits_->setMinimumWidth(260);
    auto *form = new QFormLayout;
    form->addRow(tr("Paper"), paper_);
    form->addRow(tr("Orientation"), orientation_);
    form->addRow(tr("Scale"), scale_);
    form->addRow(tr("Constraints"), constraints_);
    form->addRow(QString(), fits_);
    form->addRow(tr("File"), fileRow());
    return form;
}

QPageLayout PdfDialog::pageLayout() const
{
    return QPageLayout(
        QPageSize(QPageSize::PageSizeId(paper_->currentData().toInt())),
        QPageLayout::Orientation(orientation_->currentData().toInt()),
        QMarginsF(10, 10, 10, 10), QPageLayout::Millimeter);
}

QString PdfDialog::path() const
{
    const QString path = QDir::fromNativeSeparators(path_->text());
    return path.isEmpty() || !QFileInfo(path).suffix().isEmpty()
               ? path
               : path + ".pdf";
}

bool PdfDialog::fitsAt(double ratio) const
{
    const QSizeF page =
        pageLayout().paintRect(QPageLayout::Millimeter).size();
    const double k = ratio * mmPerUnit_;
    return !box_ || (box_->width() * k <= page.width() &&
                     box_->height() * k <= page.height());
}

void PdfDialog::chooseScale()
{
    int best = scale_->count() - 1;
    for (int i = scale_->count() - 1; i >= 0; --i)
        if (fitsAt(scale_->itemData(i).toDouble()))
            best = i;
    scale_->setCurrentIndex(best);
}

void PdfDialog::describe()
{
    preview_->update();
    const QSizeF full =
        pageLayout().fullRect(QPageLayout::Millimeter).size();
    const QString page = tr("The page is %1 × %2 mm.")
                             .arg(full.width(), 0, 'f', 0)
                             .arg(full.height(), 0, 'f', 0);
    if (!box_) {
        fits_->setText(page + " " + tr("The drawing is empty."));
        return;
    }
    const double k = ratio() * mmPerUnit_;
    fits_->setText(page + " " +
                   tr("On paper the drawing is %1 × %2 mm: %3")
                       .arg(box_->width() * k, 0, 'f', 0)
                       .arg(box_->height() * k, 0, 'f', 0)
                       .arg(fitsAt(ratio())
                                ? tr("it fits the page.")
                                : tr("it does not fit; what is outside "
                                     "the page is cut.")));
}

} // namespace

bool MainWindow::printTo(QPagedPaintDevice &device,
                         std::optional<double> ratio, bool constraints)
{
    QPainter p;
    if (!p.begin(&device))
        return false;
    // A unit of the painter is a point; text as big as on the screen.
    p.scale(device.logicalDpiX() / 72.0, device.logicalDpiY() / 72.0);
    p.setFont(pageFont(*viewer_));
    // @impl 0f87-6b20-3048-c670
    // The page as the device has it: a print dialog may have turned it
    // without its layout saying so.
    const QSizeF page(device.width() * 72.0 / device.logicalDpiX(),
                      device.height() * 72.0 / device.logicalDpiY());
    viewer_->paintPage(p, page, ratio, constraints);
    return p.end();
}

bool MainWindow::exportPdf(const QString &path, const QPageSize &size,
                           QPageLayout::Orientation orientation,
                           double ratio, bool constraints)
{
    QPdfWriter pdf(path);
    pdf.setCreator("draftpad");
    pdf.setTitle(QFileInfo(core_.path()).completeBaseName());
    pdf.setPageLayout(QPageLayout(size, orientation,
                                  QMarginsF(10, 10, 10, 10),
                                  QPageLayout::Millimeter));
    if (!printTo(pdf, ratio, constraints))
        return false;
    feedback_->setText(tr("Exported %1").arg(QDir::toNativeSeparators(path)));
    return true;
}

// @impl 0f87-6b20-3048-c670
void MainWindow::printDrawing()
{
    QPrinter printer(QPrinter::HighResolution);
    printer.setDocName(QFileInfo(core_.path()).completeBaseName());
    // Ours first: the preview, the orientation, the constraints.
    QDialog d(this);
    d.setWindowTitle(tr("Print"));
    QComboBox *constraints = constraintsChoice();
    QComboBox *orientation = orientationChoice(
        viewer_->drawingExtent(constraintsChosen(constraints)));
    auto layoutNow = [&] {
        QPageLayout l = printer.pageLayout();
        l.setOrientation(
            QPageLayout::Orientation(orientation->currentData().toInt()));
        return l;
    };
    auto *preview = new PagePreview(
        *viewer_, layoutNow, [] { return std::optional<double>(); },
        [constraints] { return constraintsChosen(constraints); });
    preview->setObjectName("pagePreview");
    auto *note = new QLabel(tr("The drawing is fitted to the page; the "
                               "printer and the paper are chosen next."));
    note->setWordWrap(true);
    note->setMinimumWidth(240);
    auto *form = new QFormLayout;
    form->addRow(tr("Orientation"), orientation);
    form->addRow(tr("Constraints"), constraints);
    form->addRow(QString(), note);
    connect(orientation, &QComboBox::currentIndexChanged, preview,
            [preview] { preview->update(); });
    connect(constraints, &QComboBox::currentIndexChanged, preview,
            [preview] { preview->update(); });
    auto *buttons =
        new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("Print..."));
    connect(buttons, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    auto *layout = new QVBoxLayout(&d);
    auto *row = new QHBoxLayout;
    row->addWidget(preview, 1);
    row->addLayout(form);
    layout->addLayout(row, 1);
    layout->addWidget(buttons);
    d.resize(820, 440);
    if (printDialogShown)
        printDialogShown(d);
    if (d.exec() != QDialog::Accepted)
        return;
    rememberConstraints(constraintsChosen(constraints));
    printer.setPageOrientation(
        QPageLayout::Orientation(orientation->currentData().toInt()));
    bool go = false;
    if (askPrinter) {
        go = askPrinter(printer);
    } else {
        QPrintDialog dialog(&printer, this);
        dialog.setWindowTitle(tr("Print the drawing"));
        go = dialog.exec() == QDialog::Accepted;
    }
    if (go)
        printTo(printer, std::nullopt, constraintsChosen(constraints));
}

void MainWindow::askExportPdf()
{
    PdfDialog d(this, core_, *viewer_);
    if (pdfDialogShown)
        pdfDialogShown(d);
    if (d.exec() != QDialog::Accepted || d.path().isEmpty())
        return;
    rememberConstraints(d.withConstraints());
    const QPageLayout page = d.pageLayout();
    if (!exportPdf(d.path(), page.pageSize(), page.orientation(), d.ratio(),
                   d.withConstraints()))
        feedback_->setText(tr("Could not write %1")
                               .arg(QDir::toNativeSeparators(d.path())));
}
