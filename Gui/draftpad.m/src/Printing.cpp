// Printing and PDF export: the drawing on paper, black on white,
// without what only helps on the screen.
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
#include <QVBoxLayout>

#include <algorithm>

// @impl 0f87-6b20-2726-41f3
QSizeF Viewer::area() const { return page_ ? *page_ : QSizeF(size()); }

double Viewer::pointsPerUnit() const
{
    double mmPerUnit = 1;
    try {
        mmPerUnit = dp::unitInMm(core_.unit().toStdString());
    } catch (...) {
    }
    return 72 / 25.4 * mmPerUnit;
}

namespace {

/// The active tab's features as shown, the top layer last.
std::vector<const Shape *> shownOnTab(const Core &core)
{
    std::vector<const Shape *> v;
    for (const Shape &s : core.shapes())
        if (s.active && core.onActiveTab(s) && core.shown(s))
            v.push_back(&s);
    std::stable_sort(v.begin(), v.end(),
                     [&core](const Shape *a, const Shape *b) {
                         return core.layerRank(*a) > core.layerRank(*b);
                     });
    return v;
}

} // namespace

std::optional<QRectF> Viewer::drawingExtent() const
{
    return shapesExtent(shownOnTab(core_));
}

void Viewer::paintPage(QPainter &p, QSizeF page, std::optional<double> ratio)
{
    const std::vector<const Shape *> order = shownOnTab(core_);
    const std::optional<QRectF> box = shapesExtent(order);
    ViewState v;
    v.center = box ? box->center() : QPointF();
    v.scale = pointsPerUnit();
    if (ratio)
        v.scale = *ratio * pointsPerUnit();
    else if (box && (box->width() > 1e-9 || box->height() > 1e-9))
        v.scale = 0.95 * std::min(page.width() / std::max(box->width(), 1e-9),
                                  page.height() /
                                      std::max(box->height(), 1e-9));

    const ViewState screen = view_;
    const auto hits = noteHits_;
    view_ = v;
    page_ = page;
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setClipRect(QRectF(QPointF(), page));
    // Geometry, points over the rest; its own color, else black, and
    // construction gray. No guides, no constraints.
    for (int pass = 1; pass <= 2; ++pass)
        for (const Shape *s : order) {
            if (s->role != "geometry" || s->kind == Shape::Kind::Guide ||
                (s->kind == Shape::Kind::Point) != (pass == 2))
                continue;
            QColor color = s->graphics.color.isValid() ? s->graphics.color
                           : s->construction ? QColor(Qt::gray)
                                             : QColor(Qt::black);
            double width = s->graphics.width > 0 &&
                                   s->kind != Shape::Kind::Point
                               ? s->graphics.width
                               : graphics::kLineWidth;
            drawShape(p, *s, color, width);
        }
    for (const Shape *s : order)
        if (s->role == "annotation")
            drawNote(p, *s);
    p.restore();
    page_.reset();
    view_ = screen;
    noteHits_ = hits;
}

bool MainWindow::printTo(QPagedPaintDevice &device,
                         std::optional<double> ratio)
{
    QPainter p;
    if (!p.begin(&device))
        return false;
    // A unit of the painter is a point; text as big as on the screen.
    p.scale(device.logicalDpiX() / 72.0, device.logicalDpiY() / 72.0);
    QFont font = viewer_->font();
    font.setPixelSize(std::max(QFontInfo(viewer_->font()).pixelSize(), 6));
    p.setFont(font);
    viewer_->paintPage(
        p, device.pageLayout().paintRect(QPageLayout::Point).size(), ratio);
    return p.end();
}

bool MainWindow::exportPdf(const QString &path, const QPageSize &size,
                           QPageLayout::Orientation orientation,
                           double ratio)
{
    QPdfWriter pdf(path);
    pdf.setCreator("draftpad");
    pdf.setTitle(QFileInfo(core_.path()).completeBaseName());
    pdf.setPageLayout(QPageLayout(size, orientation,
                                  QMarginsF(10, 10, 10, 10),
                                  QPageLayout::Millimeter));
    if (!printTo(pdf, ratio))
        return false;
    feedback_->setText(tr("Exported %1").arg(QDir::toNativeSeparators(path)));
    return true;
}

void MainWindow::printDrawing()
{
    QPrinter printer(QPrinter::HighResolution);
    printer.setDocName(QFileInfo(core_.path()).completeBaseName());
    QPrintDialog dialog(&printer, this);
    dialog.setWindowTitle(tr("Print the drawing"));
    if (dialog.exec() == QDialog::Accepted)
        printTo(printer, std::nullopt);
}

void MainWindow::askExportPdf()
{
    QDialog d(this);
    d.setWindowTitle(tr("Export PDF"));
    auto *form = new QFormLayout;
    auto *paper = new QComboBox;
    paper->setObjectName("paper");
    for (QPageSize::PageSizeId id :
         {QPageSize::A4, QPageSize::A3, QPageSize::A2, QPageSize::A1,
          QPageSize::A0, QPageSize::A5, QPageSize::Letter, QPageSize::Legal,
          QPageSize::Tabloid, QPageSize::Ledger})
        paper->addItem(QPageSize::name(id), int(id));
    auto *orientation = new QComboBox;
    orientation->setObjectName("orientation");
    orientation->addItem(tr("Landscape"), int(QPageLayout::Landscape));
    orientation->addItem(tr("Portrait"), int(QPageLayout::Portrait));
    auto *scale = new QComboBox;
    scale->setObjectName("scale");
    for (const ScaleChoice &c : scalesFor(core_.unit()))
        scale->addItem(c.label, c.ratio);
    auto *fits = new QLabel;
    fits->setObjectName("fits");
    fits->setWordWrap(true);
    auto *path = new QLineEdit;
    path->setObjectName("pdfPath");
    QFileInfo drawing(core_.path());
    path->setText(QDir::toNativeSeparators(
        core_.path().isEmpty()
            ? QDir::home().filePath(tr("drawing") + ".pdf")
            : drawing.dir().filePath(drawing.completeBaseName() + ".pdf")));
    auto *browse = new QPushButton(tr("Browse..."));
    connect(browse, &QPushButton::clicked, &d, [&d, path] {
        QString chosen = QFileDialog::getSaveFileName(
            &d, tr("Export PDF"), path->text(), tr("PDF (*.pdf)"));
        if (!chosen.isEmpty())
            path->setText(QDir::toNativeSeparators(chosen));
    });
    auto *file = new QHBoxLayout;
    file->addWidget(path, 1);
    file->addWidget(browse);
    form->addRow(tr("Paper"), paper);
    form->addRow(tr("Orientation"), orientation);
    form->addRow(tr("Scale"), scale);
    form->addRow(QString(), fits);
    form->addRow(tr("File"), file);

    // The drawing's size on paper, and the page's, in millimeters.
    const std::optional<QRectF> box = viewer_->drawingExtent();
    const double mmPerUnit = viewer_->pointsPerUnit() * 25.4 / 72;
    auto pageMm = [&] {
        QPageLayout layout(
            QPageSize(QPageSize::PageSizeId(paper->currentData().toInt())),
            QPageLayout::Orientation(orientation->currentData().toInt()),
            QMarginsF(10, 10, 10, 10), QPageLayout::Millimeter);
        return layout.paintRect(QPageLayout::Millimeter).size();
    };
    auto fitsAt = [&](double ratio) {
        QSizeF page = pageMm();
        return !box || (box->width() * ratio * mmPerUnit <= page.width() &&
                        box->height() * ratio * mmPerUnit <= page.height());
    };
    auto describe = [&] {
        if (!box) {
            fits->setText(tr("The drawing is empty."));
            return;
        }
        double ratio = scale->currentData().toDouble();
        fits->setText(
            tr("On paper the drawing is %1 × %2 mm: %3")
                .arg(box->width() * ratio * mmPerUnit, 0, 'f', 0)
                .arg(box->height() * ratio * mmPerUnit, 0, 'f', 0)
                .arg(fitsAt(ratio) ? tr("it fits the page.")
                                   : tr("it does not fit; what is outside "
                                        "the page is cut.")));
    };
    // The largest scale at which it fits, the smallest if none.
    auto bestScale = [&] {
        int best = scale->count() - 1;
        for (int i = scale->count() - 1; i >= 0; --i)
            if (fitsAt(scale->itemData(i).toDouble()))
                best = i;
        scale->setCurrentIndex(best);
    };
    bestScale();
    describe();
    connect(paper, &QComboBox::currentIndexChanged, &d, [&] {
        bestScale();
        describe();
    });
    connect(orientation, &QComboBox::currentIndexChanged, &d, [&] {
        bestScale();
        describe();
    });
    connect(scale, &QComboBox::currentIndexChanged, &d, describe);

    auto *buttons =
        new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("Export"));
    connect(buttons, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    auto *layout = new QVBoxLayout(&d);
    layout->addLayout(form);
    layout->addWidget(buttons);
    if (pdfDialogShown)
        pdfDialogShown(d);
    if (d.exec() != QDialog::Accepted || path->text().isEmpty())
        return;
    QString out = QDir::fromNativeSeparators(path->text());
    if (QFileInfo(out).suffix().isEmpty())
        out += ".pdf";
    if (!exportPdf(out,
                   QPageSize(QPageSize::PageSizeId(
                       paper->currentData().toInt())),
                   QPageLayout::Orientation(orientation->currentData().toInt()),
                   scale->currentData().toDouble()))
        feedback_->setText(tr("Could not write %1")
                               .arg(QDir::toNativeSeparators(out)));
}
