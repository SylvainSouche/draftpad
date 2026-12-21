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

void rememberConstraints(const QComboBox *c)
{
    QSettings().setValue("print/constraints", constraintsChosen(c));
}

/// Landscape for a drawing wider than tall.
QPageLayout::Orientation orientationFor(const std::optional<QRectF> &box)
{
    return box && box->height() > box->width() ? QPageLayout::Portrait
                                               : QPageLayout::Landscape;
}

} // namespace

std::optional<QRectF> Viewer::drawingExtent(bool constraints) const
{
    const std::vector<const Shape *> order = shownOnTab(core_);
    std::vector<const Shape *> geometry;
    for (const Shape *s : order)
        if (s->role == "geometry" && s->kind != Shape::Kind::Guide &&
            !s->axis)
            geometry.push_back(s);
    std::optional<QRectF> box = shapesExtent(geometry);
    // A dimension's leader may be away from what it measures: the page
    // takes it in too.
    for (const Shape *s : order) {
        if (s->role != "annotation" &&
            !(constraints && s->role == "constraint"))
            continue;
        const nlohmann::json props =
            s->data.value("props", nlohmann::json::object());
        const auto leader = props.find("leader");
        if (leader == props.end() || !leader->is_array() ||
            leader->size() != 2 || !(*leader)[0].is_number() ||
            !(*leader)[1].is_number())
            continue;
        // (united() would drop a box of no size: done by hand.)
        const double x = (*leader)[0].get<double>();
        const double y = (*leader)[1].get<double>();
        if (!box)
            box = QRectF(x, y, 0, 0);
        else
            box = QRectF(QPointF(std::min(box->left(), x),
                                 std::min(box->top(), y)),
                         QPointF(std::max(box->right(), x),
                                 std::max(box->bottom(), y)));
    }
    return box;
}

void Viewer::paintPage(QPainter &p, QSizeF page, std::optional<double> ratio,
                       bool constraints)
{
    const std::vector<const Shape *> order = shownOnTab(core_);
    const std::optional<QRectF> box = drawingExtent(constraints);
    ViewState v;
    v.center = box ? box->center() : QPointF();
    v.scale = pointsPerUnit();
    if (ratio)
        v.scale = *ratio * pointsPerUnit();
    else if (box && (box->width() > 1e-9 || box->height() > 1e-9))
        v.scale = 0.92 * std::min(page.width() / std::max(box->width(), 1e-9),
                                  page.height() /
                                      std::max(box->height(), 1e-9));

    const ViewState screen = view_;
    const auto hits = noteHits_;
    view_ = v;
    page_ = page;
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setClipRect(QRectF(QPointF(), page));
    // Geometry, points over the rest, in the print styles. No guides;
    // constraints if asked, as annotations.
    // @impl 0f87-6b22-88ef-7110
    // Walls without their lines, nor the points only those are on.
    drawWalls(p, order);
    drawOpenings(p, order);
    std::set<std::string> ofAxes, ofOthers;
    for (const Shape *s : order)
        if (s->role == "geometry")
            for (const nlohmann::json &r :
                 s->data.value("refs", nlohmann::json::array()))
                if (r.is_string())
                    (s->axis ? ofAxes : ofOthers).insert(r);
    for (int pass = 1; pass <= 2; ++pass)
        for (const Shape *s : order) {
            if (s->axis || s->face ||
                (s->anonymous && ofAxes.count(s->id) &&
                 !ofOthers.count(s->id)))
                continue;
            if (s->role != "geometry" || s->kind == Shape::Kind::Guide ||
                (s->kind == Shape::Kind::Point) != (pass == 2))
                continue;
            drawShape(p, *s, lookOf(*s));
        }
    for (const Shape *s : order)
        if (s->role == "annotation" ||
            (constraints && s->role == "constraint"))
            drawNote(p, *s);
    p.restore();
    page_.reset();
    view_ = screen;
    noteHits_ = hits;
}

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
    auto *orientation = new QComboBox;
    orientation->setObjectName("orientation");
    orientation->addItem(tr("Landscape"), int(QPageLayout::Landscape));
    orientation->addItem(tr("Portrait"), int(QPageLayout::Portrait));
    orientation->setCurrentIndex(orientation->findData(int(orientationFor(
        viewer_->drawingExtent(constraintsChosen(constraints))))));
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
    rememberConstraints(constraints);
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
    fits->setMinimumWidth(260);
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
    QComboBox *constraints = constraintsChoice();
    form->addRow(tr("Constraints"), constraints);
    form->addRow(QString(), fits);
    form->addRow(tr("File"), file);

    // The drawing's size on paper, and the page's, in millimeters.
    std::optional<QRectF> box =
        viewer_->drawingExtent(constraintsChosen(constraints));
    orientation->setCurrentIndex(
        orientation->findData(int(orientationFor(box))));
    const double mmPerUnit = viewer_->pointsPerUnit() * 25.4 / 72;
    auto layoutNow = [&] {
        return QPageLayout(
            QPageSize(QPageSize::PageSizeId(paper->currentData().toInt())),
            QPageLayout::Orientation(orientation->currentData().toInt()),
            QMarginsF(10, 10, 10, 10), QPageLayout::Millimeter);
    };
    auto pageMm = [&] {
        return layoutNow().paintRect(QPageLayout::Millimeter).size();
    };
    auto *preview =
        new PagePreview(
            *viewer_, layoutNow,
            [scale] {
                return std::optional<double>(scale->currentData().toDouble());
            },
            [constraints] { return constraintsChosen(constraints); });
    preview->setObjectName("pagePreview");
    auto fitsAt = [&](double ratio) {
        QSizeF page = pageMm();
        return !box || (box->width() * ratio * mmPerUnit <= page.width() &&
                        box->height() * ratio * mmPerUnit <= page.height());
    };
    auto describe = [&] {
        preview->update();
        QSizeF full = layoutNow().fullRect(QPageLayout::Millimeter).size();
        QString page = tr("The page is %1 × %2 mm.")
                           .arg(full.width(), 0, 'f', 0)
                           .arg(full.height(), 0, 'f', 0);
        if (!box) {
            fits->setText(page + " " + tr("The drawing is empty."));
            return;
        }
        double ratio = scale->currentData().toDouble();
        fits->setText(
            page + " " +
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
    connect(constraints, &QComboBox::currentIndexChanged, &d, [&] {
        box = viewer_->drawingExtent(constraintsChosen(constraints));
        bestScale();
        describe();
    });

    auto *buttons =
        new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("Export"));
    connect(buttons, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    auto *layout = new QVBoxLayout(&d);
    auto *row = new QHBoxLayout;
    row->addWidget(preview, 1);
    row->addLayout(form);
    layout->addLayout(row, 1);
    layout->addWidget(buttons);
    d.resize(900, 460);
    if (pdfDialogShown)
        pdfDialogShown(d);
    if (d.exec() != QDialog::Accepted || path->text().isEmpty())
        return;
    rememberConstraints(constraints);
    QString out = QDir::fromNativeSeparators(path->text());
    if (QFileInfo(out).suffix().isEmpty())
        out += ".pdf";
    if (!exportPdf(out,
                   QPageSize(QPageSize::PageSizeId(
                       paper->currentData().toInt())),
                   QPageLayout::Orientation(orientation->currentData().toInt()),
                   scale->currentData().toDouble(),
                   constraintsChosen(constraints)))
        feedback_->setText(tr("Could not write %1")
                               .arg(QDir::toNativeSeparators(out)));
}
