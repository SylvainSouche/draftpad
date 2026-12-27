// What leaves the window: pages, and the socket for scripts.
#include "SelfTest.h"

#include <dp/Session.h>

#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QPageSize>
#include <QPainter>
#include <QPrinter>
#include <QRegularExpression>
#include <QSettings>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTimer>

#ifndef _WIN32
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

using json = nlohmann::json;

// Printing and PDF export.
void SelfTest::printing()
{
    {
        core.run("document.new", {{"unit", "mm"}});
        auto line = [&](const char *name, QPointF a, QPointF b) {
            json refs = {{a.x(), a.y()}, {b.x(), b.y()}};
            core.run("feature.create",
                     {{"type", "line"}, {"name", name}, {"refs", refs}});
        };
        line("W", {0, 0}, {100, 0});
        line("H", {0, 0}, {0, 50});
        core.run("feature.create",
                 {{"type", "horizontal"}, {"refs", {"W"}}});
        // Ink near a point of a page drawn in points, 2 points around.
        auto inkNear = [](const QImage &img, QPointF at) {
            for (int dx = -2; dx <= 2; ++dx)
                for (int dy = -2; dy <= 2; ++dy) {
                    QPoint q = at.toPoint() + QPoint(dx, dy);
                    if (img.rect().contains(q) &&
                        img.pixelColor(q).lightness() < 160)
                        return true;
                }
            return false;
        };
        auto pageOf = [&](QSizeF size, std::optional<double> ratio,
                          bool constraints = false) {
            QImage img(size.toSize(), QImage::Format_ARGB32);
            img.fill(Qt::white);
            {
                QPainter p(&img);
                v.paintPage(p, size, ratio, constraints);
            }
            return img;
        };
        // At 1:2, 100 mm is 50 mm on paper: 141.7 points, centered on
        // the drawing's middle (50, 25).
        const double pt = 72 / 25.4;
        QImage half = pageOf({300, 300}, 0.5);
        double y = 150 + 25 * 0.5 * pt;
        check("page at 1:2: the line its length on paper",
              inkNear(half, {150 - 50 * 0.5 * pt + 4, y}) &&
                  inkNear(half, {150 + 50 * 0.5 * pt - 4, y}) &&
                  !inkNear(half, {150 - 50 * 0.5 * pt - 8, y}) &&
                  !inkNear(half, {150 + 50 * 0.5 * pt + 8, y}));
        // Fitted: 92% of the page's width.
        QImage fitted = pageOf({400, 300}, std::nullopt);
        double k = 0.92 * 4; // points per mm
        y = 150 + 25 * k;
        check("page fitted: the drawing fills it",
              inkNear(fitted, {200 - 50 * k + 4, y}) &&
                  inkNear(fitted, {200 + 50 * k - 4, y}) &&
                  !inkNear(fitted, {200 - 50 * k - 8, y}));
        // Black on white: no grid, frame, constraint or color.
        bool gray = true;
        for (int x = 0; x < fitted.width() && gray; ++x)
            for (int yy = 0; yy < fitted.height() && gray; ++yy)
                gray = fitted.pixelColor(x, yy).hsvSaturation() < 40;
        check("page: black on white only", gray);
        // Constraints, when asked: the horizontal's mark, in black.
        auto inkCount = [](const QImage &img) {
            int n = 0;
            for (int x = 0; x < img.width(); ++x)
                for (int yy = 0; yy < img.height(); ++yy)
                    n += img.pixelColor(x, yy).lightness() < 160;
            return n;
        };
        QImage withConstraints = pageOf({400, 300}, std::nullopt, true);
        bool grayToo = true;
        for (int x = 0; x < withConstraints.width() && grayToo; ++x)
            for (int yy = 0; yy < withConstraints.height() && grayToo; ++yy)
                grayToo =
                    withConstraints.pixelColor(x, yy).hsvSaturation() < 40;
        check("page: constraints printed as annotations, in black",
              inkCount(withConstraints) > inkCount(fitted) + 20 && grayToo,
              QString("%1 against %2")
                  .arg(inkCount(withConstraints))
                  .arg(inkCount(fitted)));

        QTemporaryDir out;
        auto pdfBox = [](const QString &path) -> QSizeF {
            QFile f(path);
            if (!f.open(QIODevice::ReadOnly))
                return {};
            QByteArray data = f.readAll();
            if (!data.startsWith("%PDF"))
                return {};
            static const QRegularExpression box(
                "/MediaBox \\[\\s*0\\s+0\\s+([0-9.]+)\\s+([0-9.]+)");
            QRegularExpressionMatch m = box.match(QString::fromLatin1(data));
            return m.hasMatch() ? QSizeF(m.captured(1).toDouble(),
                                         m.captured(2).toDouble())
                                : QSizeF();
        };
        auto near = [](QSizeF a, QSizeF b) {
            return std::abs(a.width() - b.width()) < 1 &&
                   std::abs(a.height() - b.height()) < 1;
        };
        QString a3 = QDir(out.path()).filePath("a3.pdf");
        bool written = window.exportPdf(a3, QPageSize(QPageSize::A3),
                                        QPageLayout::Landscape, 0.5);
        check("export pdf: A3 landscape",
              written && near(pdfBox(a3), {1190.55, 841.89}),
              QString("%1 x %2")
                  .arg(pdfBox(a3).width())
                  .arg(pdfBox(a3).height()));

        // The dialog: the largest scale that fits is offered first.
        QString chosen = QDir(out.path()).filePath("chosen.pdf");
        QString offered, fitsText;
        // The preview: the page's box (white) and the drawing's (ink)
        // in it, in pixels.
        struct Seen {
            QRect page, ink;
        };
        auto seen = [](QWidget *w) {
            Seen r;
            if (!w)
                return r;
            QImage img = w->grab().toImage();
            int x0 = img.width(), y0 = img.height(), x1 = -1, y1 = -1;
            for (int y = 0; y < img.height(); ++y)
                for (int x = 0; x < img.width(); ++x)
                    if (img.pixelColor(x, y).lightness() >= 250) {
                        x0 = std::min(x0, x);
                        y0 = std::min(y0, y);
                        x1 = std::max(x1, x);
                        y1 = std::max(y1, y);
                    }
            if (x1 < 0)
                return r;
            r.page = QRect(QPoint(x0, y0), QPoint(x1, y1));
            int i0 = x1, j0 = y1, i1 = -1, j1 = -1;
            for (int y = y0 + 2; y < y1 - 2; ++y)
                for (int x = x0 + 2; x < x1 - 2; ++x)
                    if (img.pixelColor(x, y).lightness() < 128) {
                        i0 = std::min(i0, x);
                        j0 = std::min(j0, y);
                        i1 = std::max(i1, x);
                        j1 = std::max(j1, y);
                    }
            if (i1 >= 0)
                r.ink = QRect(QPoint(i0, j0), QPoint(i1, j1));
            return r;
        };
        Seen landscape, portrait;
        window.pdfDialogShown = [&](QDialog &d) {
            QTimer::singleShot(0, &d, [&] {
                auto *paper = d.findChild<QComboBox *>("paper");
                auto *scale = d.findChild<QComboBox *>("scale");
                auto *preview = d.findChild<QWidget *>("pagePreview");
                offered = scale->currentText(); // A4 landscape: 2:1
                fitsText = d.findChild<QLabel *>("fits")->text();
                landscape = seen(preview);
                paper->setCurrentIndex(
                    paper->findData(int(QPageSize::Letter)));
                d.findChild<QComboBox *>("orientation")
                    ->setCurrentIndex(1); // portrait
                portrait = seen(preview);
                d.findChild<QLineEdit *>("pdfPath")->setText(chosen);
                d.accept();
            });
        };
        window.findChild<QAction *>("exportPdf")->trigger();
        window.pdfDialogShown = nullptr;
        check("export pdf dialog: the largest scale that fits",
              offered == "2:1" && fitsText.contains("200"), offered);
        // A4 landscape is 297 x 210 mm; at 2:1 the 100 mm line is 200
        // of its 297 mm. Letter portrait is 612 x 792 points.
        auto aspect = [](QRect r) {
            return r.height() > 0 ? double(r.width()) / r.height() : 0;
        };
        check("export pdf preview: the page's shape and orientation",
              std::abs(aspect(landscape.page) - 297.0 / 210) < 0.03 &&
                  std::abs(aspect(portrait.page) - 612.0 / 792) < 0.03,
              QString("%1, %2")
                  .arg(aspect(landscape.page))
                  .arg(aspect(portrait.page)));
        double across = landscape.page.width() > 0
                            ? double(landscape.ink.width()) /
                                  landscape.page.width()
                            : 0;
        check("export pdf preview: the drawing at its scale",
              std::abs(across - 200.0 / 297) < 0.03, QString::number(across));
        check("export pdf dialog: letter portrait written",
              near(pdfBox(chosen), {612, 792}),
              QString("%1 x %2")
                  .arg(pdfBox(chosen).width())
                  .arg(pdfBox(chosen).height()));

        // Print: on a printer writing a PDF, fitted to its page.
        QString printed = QDir(out.path()).filePath("printed.pdf");
        QPrinter printer(QPrinter::HighResolution);
        printer.setOutputFormat(QPrinter::PdfFormat);
        printer.setOutputFileName(printed);
        printer.setPageSize(QPageSize(QPageSize::A4));
        check("print: fitted on the printer's page",
              window.printTo(printer, std::nullopt) &&
                  near(pdfBox(printed), {595.28, 841.89}),
              QString("%1 x %2")
                  .arg(pdfBox(printed).width())
                  .arg(pdfBox(printed).height()));

        // File > Print: our dialog, landscape for this wide drawing, the
        // constraints left out; the page printed is landscape.
        QString viaMenu = QDir(out.path()).filePath("menu.pdf");
        QString orientationOffered;
        window.printDialogShown = [&](QDialog &d) {
            QTimer::singleShot(0, &d, [&] {
                orientationOffered =
                    d.findChild<QComboBox *>("orientation")->currentText();
                d.findChild<QComboBox *>("constraints")->setCurrentIndex(1);
                d.accept();
            });
        };
        window.askPrinter = [&](QPrinter &pr) {
            pr.setOutputFormat(QPrinter::PdfFormat);
            pr.setOutputFileName(viaMenu);
            pr.setPageSize(QPageSize(QPageSize::A4));
            return true;
        };
        window.findChild<QAction *>("print")->trigger();
        window.printDialogShown = nullptr;
        window.askPrinter = nullptr;
        check("print dialog: landscape for a wide drawing, printed so",
              orientationOffered == "Landscape" &&
                  near(pdfBox(viaMenu), {841.89, 595.28}),
              QString("%1, %2 x %3")
                  .arg(orientationOffered)
                  .arg(pdfBox(viaMenu).width())
                  .arg(pdfBox(viaMenu).height()));
        check("print dialog: the constraints choice remembered",
              !QSettings().value("print/constraints", true).toBool());
        QSettings().remove("print/constraints");

        // A dimension placed away from what it measures: the page takes
        // its leader in, a constraint's only when constraints print.
        core.run("feature.create",
                 {{"type", "length"},
                  {"refs", {"H"}},
                  {"props", {{"constraint", false}, {"leader", {-30, 25}}}}});
        core.run("feature.create",
                 {{"type", "length"},
                  {"refs", {"W"}},
                  {"props", {{"leader", {50, -40}}}}});
        std::optional<QRectF> notes = v.drawingExtent(false);
        std::optional<QRectF> all = v.drawingExtent(true);
        check("page box: an annotation's leader in, a constraint's if asked",
              notes && all && std::abs(notes->left() + 30) < 1e-9 &&
                  std::abs(notes->top()) < 1e-9 &&
                  std::abs(all->top() + 40) < 1e-9);
    }
}

// The local socket: a script changes the open drawing.
void SelfTest::scripts()
{
    // @impl 0f87-6b1a-4b77-4b19
#ifndef _WIN32
    {
        QTemporaryDir sockets;
        QFile::setPermissions(sockets.path(), QFileDevice::ReadOwner |
                                                  QFileDevice::WriteOwner |
                                                  QFileDevice::ExeOwner);
        QString path = core.serve(QDir(sockets.path()).filePath("t.sock"));
        check("serving", !path.isEmpty() && core.socketPath() == path);
        int fd = socket(AF_UNIX, SOCK_STREAM, 0);
        sockaddr_un addr{};
        addr.sun_family = AF_UNIX;
        std::snprintf(addr.sun_path, sizeof addr.sun_path, "%s",
                      qPrintable(path));
        bool connected =
            fd >= 0 &&
            ::connect(fd, reinterpret_cast<sockaddr *>(&addr), sizeof addr) ==
                0;
        json call = {{"jsonrpc", "2.0"}, {"id", 1}, {"method", "tools/call"}};
        call["params"] = {{"name", "feature_create"},
                          {"arguments", {{"type", "point"},
                                         {"name", "FromScript"},
                                         {"params", {1, 2}}}}};
        std::string request = call.dump() + "\n";
        if (connected)
            connected = ::write(fd, request.data(), request.size()) ==
                        ssize_t(request.size());
        QElapsedTimer t;
        t.start();
        while (!shapeNamed("FromScript") && t.elapsed() < 3000)
            QApplication::processEvents(QEventLoop::AllEvents, 50);
        check("a script changes the open drawing",
              connected && shapeNamed("FromScript"));
        // A script switching tabs changes no version, but what is shown.
        std::string first = core.tabs().front().id;
        core.run("tab.create");
        json activate = {{"jsonrpc", "2.0"},
                         {"id", 2},
                         {"method", "tools/call"}};
        activate["params"] = {{"name", "tab_activate"},
                              {"arguments", {{"tab", first}}}};
        std::string again = activate.dump() + "\n";
        if (connected)
            connected = ::write(fd, again.data(), again.size()) ==
                        ssize_t(again.size());
        t.restart();
        while (core.activeTab().id != first && t.elapsed() < 3000)
            QApplication::processEvents(QEventLoop::AllEvents, 50);
        check("a script's tab switch shows",
              connected && core.activeTab().id == first);
        if (fd >= 0)
            ::close(fd);
        t.restart();
        while (core.session().lease() && t.elapsed() < 3000)
            QApplication::processEvents(QEventLoop::AllEvents, 50);
        check("a script that leaves gives its lease back",
              !core.session().lease());
    }
#endif
}
