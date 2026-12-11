#include "Symbols.h"
#include "Core.h"

#include <dp/Error.h>
#include <dp/Session.h>
#include <dp/Symbol.h>

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QSettings>
#include <QVBoxLayout>

#include <algorithm>
#include <map>
#include <set>

using json = nlohmann::json;

namespace {

/// The key in the settings of the folders the user added as libraries.
const char *kLibrariesKey = "symbols/libraries";

SymbolArt artOf(const dp::Symbol &s)
{
    SymbolArt art;
    art.box = QRectF(s.x, s.y, s.width, s.height);
    art.title = QString::fromStdString(s.title);
    using Op = dp::SymbolPath::Step::Op;
    for (const dp::SymbolPath &p : s.paths) {
        SymbolArt::Part part;
        for (const auto &st : p.steps) {
            switch (st.op) {
            case Op::Move:
                part.path.moveTo(st.x[2], st.y[2]);
                break;
            case Op::Line:
                part.path.lineTo(st.x[2], st.y[2]);
                break;
            case Op::Cubic:
                part.path.cubicTo(st.x[0], st.y[0], st.x[1], st.y[1],
                                  st.x[2], st.y[2]);
                break;
            case Op::Close:
                part.path.closeSubpath();
                break;
            }
        }
        part.path.setFillRule(p.evenOdd ? Qt::OddEvenFill : Qt::WindingFill);
        part.stroke = p.stroke;
        part.fill = p.fill;
        part.width = p.width;
        QRectF r = part.path.boundingRect();
        if (part.stroke)
            r.adjust(-p.width / 2, -p.width / 2, p.width / 2, p.width / 2);
        art.ink = art.ink.isNull() ? r : art.ink.united(r);
        art.parts.push_back(std::move(part));
    }
    return art;
}

QStringList savedLibraries()
{
    return QSettings().value(kLibrariesKey).toStringList();
}

void saveLibraries(const QStringList &paths)
{
    QSettings().setValue(kLibrariesKey, paths);
}

} // namespace

const SymbolArt *symbolArt(Core &core, const std::string &key)
{
    // Read once per key and source: a drawing may keep an older copy of
    // a library's symbol than the library has.
    static std::map<std::string, std::pair<std::string, SymbolArt>> cache;
    if (key.empty())
        return nullptr;
    try {
        const std::string &svg = core.session().symbolSource(key);
        auto it = cache.find(key);
        if (it == cache.end() || it->second.first != svg)
            it = cache.insert_or_assign(key, std::pair{svg, artOf(
                                                     dp::parseSymbol(svg))})
                     .first;
        return &it->second.second;
    } catch (const dp::Error &) {
        return nullptr;
    }
}

void drawSymbol(QPainter &p, const SymbolArt &art, QPointF c, double size,
                const QColor &color, double minWidth)
{
    const double side = std::max(art.box.width(), art.box.height());
    if (side <= 0 || size <= 0)
        return;
    const double k = size / side;
    p.save();
    p.translate(c);
    p.scale(k, k);
    p.translate(-art.box.center());
    for (const SymbolArt::Part &part : art.parts) {
        if (part.stroke) {
            QPen pen(color, std::max(part.width, minWidth / k));
            pen.setCapStyle(Qt::RoundCap);
            pen.setJoinStyle(Qt::RoundJoin);
            p.setPen(pen);
        } else {
            p.setPen(Qt::NoPen);
        }
        p.setBrush(part.fill ? QBrush(color) : Qt::NoBrush);
        p.drawPath(part.path);
    }
    p.restore();
}

QIcon symbolIcon(const SymbolArt &art, int size)
{
    const qreal ratio = 2;
    QPixmap pix(QSize(size, size) * ratio);
    pix.setDevicePixelRatio(ratio);
    pix.fill(Qt::transparent);
    QPainter p(&pix);
    p.setRenderHint(QPainter::Antialiasing);
    drawSymbol(p, art, QPointF(size, size) / 2, size - 2,
               QPalette().color(QPalette::Text), 1);
    return QIcon(pix);
}

QStringList loadSymbolLibraries(Core &core)
{
    QStringList kept, failures;
    for (const QString &path : savedLibraries()) {
        if (!QDir(path).exists())
            continue; // gone: forgotten
        kept << path;
        if (!core.run("library.add", {{"path", path.toStdString()}}))
            failures << path;
    }
    saveLibraries(kept);
    return failures;
}

// @impl 0f87-6b1c-3f2d-be22
std::optional<std::string>
chooseSymbol(QWidget *parent, Core &core, const std::string &current,
             const std::function<void(QDialog &)> &shown)
{
    QDialog dialog(parent);
    dialog.setObjectName("symbolChooser");
    dialog.setWindowTitle(QObject::tr("Choose a symbol"));
    dialog.resize(720, 520);
    auto *layout = new QVBoxLayout(&dialog);

    auto *top = new QHBoxLayout;
    auto *library = new QComboBox;
    library->setObjectName("symbolLibrary");
    auto *search = new QLineEdit;
    search->setObjectName("symbolSearch");
    search->setPlaceholderText(QObject::tr("Search"));
    search->setClearButtonEnabled(true);
    top->addWidget(new QLabel(QObject::tr("Library")));
    top->addWidget(library, 1);
    top->addWidget(search, 2);
    layout->addLayout(top);

    auto *middle = new QHBoxLayout;
    auto *categories = new QListWidget;
    categories->setObjectName("symbolCategories");
    categories->setMaximumWidth(170);
    auto *symbols = new QListWidget;
    symbols->setObjectName("symbolList");
    symbols->setViewMode(QListView::IconMode);
    symbols->setIconSize(QSize(40, 40));
    symbols->setGridSize(QSize(112, 96));
    symbols->setResizeMode(QListView::Adjust);
    symbols->setMovement(QListView::Static);
    symbols->setWordWrap(true);
    symbols->setTextElideMode(Qt::ElideNone);
    middle->addWidget(categories);
    middle->addWidget(symbols, 1);
    layout->addLayout(middle, 1);

    auto *note = new QLabel;
    note->setObjectName("symbolNote");
    note->setWordWrap(true);
    layout->addWidget(note);

    auto *bottom = new QHBoxLayout;
    auto *add = new QPushButton(QObject::tr("Add library..."));
    add->setObjectName("addLibrary");
    add->setToolTip(QObject::tr("A folder of SVG files, its subfolders "
                                "the categories"));
    auto *remove = new QPushButton(QObject::tr("Remove library"));
    remove->setObjectName("removeLibrary");
    auto *box =
        new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    bottom->addWidget(add);
    bottom->addWidget(remove);
    bottom->addStretch();
    bottom->addWidget(box);
    layout->addLayout(bottom);

    // The libraries, and what each holds; filled again after an add.
    auto fillLibraries = [&](const std::string &select) {
        library->clear();
        library->addItem(QObject::tr("All libraries"), QString());
        for (const dp::SymbolLibrary &l :
             core.session().symbolLibraries().all())
            library->addItem(QString::fromStdString(l.name),
                             QString::fromStdString(l.name));
        int i = library->findData(QString::fromStdString(select));
        library->setCurrentIndex(std::max(0, i));
    };
    auto fillCategories = [&] {
        const QString lib = library->currentData().toString();
        std::set<QString> names;
        for (const dp::SymbolLibrary &l :
             core.session().symbolLibraries().all())
            if (lib.isEmpty() || QString::fromStdString(l.name) == lib)
                for (const dp::SymbolEntry &e : l.symbols)
                    names.insert(QString::fromStdString(e.category));
        const QString was = categories->currentItem()
                                ? categories->currentItem()->text()
                                : QString();
        categories->clear();
        categories->addItem(QObject::tr("All"));
        for (const QString &n : names)
            categories->addItem(n);
        auto found = categories->findItems(was, Qt::MatchExactly);
        categories->setCurrentItem(found.isEmpty() ? categories->item(0)
                                                   : found.front());
        remove->setEnabled(!lib.isEmpty() && lib != dp::kDefaultLibrary);
    };
    auto fillSymbols = [&] {
        const QString lib = library->currentData().toString();
        const QString category =
            categories->currentRow() > 0 ? categories->currentItem()->text()
                                         : QString();
        const QString text = search->text().trimmed();
        symbols->clear();
        for (const dp::SymbolLibrary &l :
             core.session().symbolLibraries().all())
            for (const dp::SymbolEntry &e : l.symbols) {
                const QString title = QString::fromStdString(e.title);
                if ((!lib.isEmpty() && QString::fromStdString(l.name) != lib) ||
                    (!category.isEmpty() &&
                     QString::fromStdString(e.category) != category) ||
                    (!text.isEmpty() &&
                     !title.contains(text, Qt::CaseInsensitive) &&
                     !QString::fromStdString(e.key).contains(
                         text, Qt::CaseInsensitive)))
                    continue;
                const SymbolArt *art = symbolArt(core, e.key);
                auto *item = new QListWidgetItem(
                    art ? symbolIcon(*art, 40) : QIcon(), title, symbols);
                item->setData(Qt::UserRole, QString::fromStdString(e.key));
                item->setToolTip(QString::fromStdString(e.key));
                if (e.key == current)
                    symbols->setCurrentItem(item);
            }
        if (!symbols->currentItem() && symbols->count() > 0)
            symbols->setCurrentRow(0);
        box->button(QDialogButtonBox::Ok)->setEnabled(symbols->count() > 0);
    };
    // Opens on the library and category of the current symbol.
    std::string startLibrary;
    if (const dp::SymbolEntry *e =
            core.session().symbolLibraries().find(current))
        startLibrary = e->library;
    fillLibraries(startLibrary);
    fillCategories();
    if (const dp::SymbolEntry *e =
            core.session().symbolLibraries().find(current)) {
        auto found = categories->findItems(QString::fromStdString(e->category),
                                           Qt::MatchExactly);
        if (!found.isEmpty())
            categories->setCurrentItem(found.front());
    }
    fillSymbols();
    QObject::connect(library, &QComboBox::currentIndexChanged, &dialog, [&] {
        fillCategories();
        fillSymbols();
    });
    QObject::connect(categories, &QListWidget::currentRowChanged, &dialog,
                     [&] { fillSymbols(); });
    QObject::connect(search, &QLineEdit::textChanged, &dialog,
                     [&] { fillSymbols(); });
    QObject::connect(symbols, &QListWidget::itemDoubleClicked, &dialog,
                     &QDialog::accept);
    QObject::connect(box, &QDialogButtonBox::accepted, &dialog,
                     &QDialog::accept);
    QObject::connect(box, &QDialogButtonBox::rejected, &dialog,
                     &QDialog::reject);
    QObject::connect(&core, &Core::failed, &dialog,
                     [note](const QString &m) { note->setText(m); });

    // A folder of the user's: added to the core, kept in the settings;
    // what could not be read is said.
    QObject::connect(add, &QPushButton::clicked, &dialog, [&] {
        QString path = dialog.property("libraryPath").toString();
        if (path.isEmpty())
            path = QFileDialog::getExistingDirectory(
                &dialog, QObject::tr("A folder of SVG symbols"));
        dialog.setProperty("libraryPath", QVariant());
        if (path.isEmpty())
            return;
        auto r = core.run("library.add", {{"path", path.toStdString()}});
        if (!r)
            return;
        QStringList kept = savedLibraries();
        if (!kept.contains(path))
            saveLibraries(kept << path);
        QString text = QObject::tr("%1: %n symbol(s) added", nullptr,
                                   (*r)["symbols"].get<int>())
                           .arg(QString::fromStdString((*r)["name"]));
        for (const json &f : (*r)["refused"])
            text += "\n" + QObject::tr("%1 left out: %2")
                               .arg(QString::fromStdString(f["file"]),
                                    QString::fromStdString(f["reason"]));
        note->setText(text);
        fillLibraries((*r)["name"]);
        fillCategories();
        fillSymbols();
    });
    QObject::connect(remove, &QPushButton::clicked, &dialog, [&] {
        const std::string name =
            library->currentData().toString().toStdString();
        std::string path;
        for (const dp::SymbolLibrary &l :
             core.session().symbolLibraries().all())
            if (l.name == name)
                path = l.path;
        if (!core.run("library.remove", {{"name", name}}))
            return;
        QStringList kept = savedLibraries();
        kept.removeAll(QString::fromStdString(path));
        saveLibraries(kept);
        note->setText(QObject::tr("%1 removed; drawings keep their copies "
                                  "of its symbols")
                          .arg(QString::fromStdString(name)));
        fillLibraries("");
        fillCategories();
        fillSymbols();
    });

    if (shown)
        shown(dialog);
    if (dialog.exec() != QDialog::Accepted || !symbols->currentItem())
        return std::nullopt;
    return symbols->currentItem()->data(Qt::UserRole).toString().toStdString();
}
