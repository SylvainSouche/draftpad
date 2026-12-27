// Choosing a symbol: the libraries, their categories, a search; the
// user's own libraries, added and removed.
#include "SymbolChooser.h"

#include "Core.h"
#include "Symbols.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSettings>
#include <QVBoxLayout>

#include <algorithm>

using json = nlohmann::json;

namespace {

/// The key in the settings of the folders the user added as libraries.
const char *kLibrariesKey = "symbols/libraries";

QStringList savedLibraries()
{
    return QSettings().value(kLibrariesKey).toStringList();
}

void saveLibraries(const QStringList &paths)
{
    QSettings().setValue(kLibrariesKey, paths);
}

QString text(const json &j, const char *key)
{
    return QString::fromStdString(j.value(key, ""));
}

template <class W> W *named(W *widget, const char *name)
{
    widget->setObjectName(name);
    return widget;
}

} // namespace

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

SymbolChooser::SymbolChooser(QWidget *parent, Core &core,
                             const std::string &current)
    : QDialog(parent), core_(core), current_(current)
{
    setObjectName("symbolChooser");
    setWindowTitle(tr("Choose a symbol"));
    resize(720, 520);
    build();
    // Opens on the library and the category of the current symbol.
    read();
    auto it = std::find_if(symbols_.begin(), symbols_.end(),
                           [&](const json &s) { return s["key"] == current; });
    const json at = it == symbols_.end() ? json::object() : *it;
    fillLibraries(text(at, "library"));
    fillCategories(text(at, "category"));
    fillSymbols();
    connect(library_, &QComboBox::currentIndexChanged, this, [this] {
        fillCategories(category());
        fillSymbols();
    });
    connect(categories_, &QListWidget::currentRowChanged, this,
            &SymbolChooser::fillSymbols);
    connect(search_, &QLineEdit::textChanged, this,
            &SymbolChooser::fillSymbols);
    connect(list_, &QListWidget::itemDoubleClicked, this, &QDialog::accept);
    connect(&core_, &Core::failed, note_, &QLabel::setText);
}

void SymbolChooser::build()
{
    auto *layout = new QVBoxLayout(this);
    auto *top = new QHBoxLayout;
    library_ = named(new QComboBox, "symbolLibrary");
    search_ = named(new QLineEdit, "symbolSearch");
    search_->setPlaceholderText(tr("Search"));
    search_->setClearButtonEnabled(true);
    top->addWidget(new QLabel(tr("Library")));
    top->addWidget(library_, 1);
    top->addWidget(search_, 2);
    layout->addLayout(top);

    auto *middle = new QHBoxLayout;
    categories_ = named(new QListWidget, "symbolCategories");
    categories_->setMaximumWidth(170);
    list_ = named(new QListWidget, "symbolList");
    list_->setViewMode(QListView::IconMode);
    list_->setIconSize(QSize(40, 40));
    list_->setGridSize(QSize(112, 96));
    list_->setResizeMode(QListView::Adjust);
    list_->setMovement(QListView::Static);
    list_->setWordWrap(true);
    list_->setTextElideMode(Qt::ElideNone);
    middle->addWidget(categories_);
    middle->addWidget(list_, 1);
    layout->addLayout(middle, 1);
    note_ = named(new QLabel, "symbolNote");
    note_->setWordWrap(true);
    layout->addWidget(note_);

    auto *bottom = new QHBoxLayout;
    auto *add = named(new QPushButton(tr("Add library...")), "addLibrary");
    add->setToolTip(tr("A folder of SVG files, its subfolders the "
                       "categories"));
    remove_ = named(new QPushButton(tr("Remove library")), "removeLibrary");
    auto *box =
        new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    ok_ = box->button(QDialogButtonBox::Ok);
    bottom->addWidget(add);
    bottom->addWidget(remove_);
    bottom->addStretch();
    bottom->addWidget(box);
    layout->addLayout(bottom);
    connect(box, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(add, &QPushButton::clicked, this, &SymbolChooser::addLibrary);
    connect(remove_, &QPushButton::clicked, this,
            &SymbolChooser::removeLibrary);
}

void SymbolChooser::read()
{
    libraries_ = core_.run("library.list").value_or(json::array());
    symbols_ = core_.run("symbol.list").value_or(json::array());
}

QString SymbolChooser::category() const
{
    return categories_->currentRow() > 0 ? categories_->currentItem()->text()
                                         : QString();
}

void SymbolChooser::fillLibraries(const QString &select)
{
    const QSignalBlocker quiet(library_);
    library_->clear();
    library_->addItem(tr("All libraries"), QString());
    for (const json &l : libraries_)
        library_->addItem(text(l, "name"), text(l, "name"));
    library_->setCurrentIndex(std::max(0, library_->findData(select)));
}

void SymbolChooser::fillCategories(const QString &select)
{
    const QSignalBlocker quiet(categories_);
    const QString lib = library_->currentData().toString();
    QStringList names;
    for (const json &l : libraries_)
        if (lib.isEmpty() || text(l, "name") == lib)
            for (const json &c : l["categories"])
                names << QString::fromStdString(c);
    names.sort();
    names.removeDuplicates();
    categories_->clear();
    categories_->addItem(tr("All"));
    categories_->addItems(names);
    categories_->setCurrentRow(int(names.indexOf(select)) + 1);
    // The default library stays: it is the first one, after "All".
    remove_->setEnabled(library_->currentIndex() > 1);
}

void SymbolChooser::fillSymbols()
{
    const QString lib = library_->currentData().toString();
    const QString in = category(), asked = search_->text().trimmed();
    auto offered = [&](const json &s) {
        return (lib.isEmpty() || text(s, "library") == lib) &&
               (in.isEmpty() || text(s, "category") == in) &&
               (asked.isEmpty() ||
                text(s, "title").contains(asked, Qt::CaseInsensitive) ||
                text(s, "key").contains(asked, Qt::CaseInsensitive));
    };
    list_->clear();
    for (const json &s : symbols_) {
        if (!offered(s))
            continue;
        const std::string key = s["key"];
        const SymbolArt *art = symbolArt(core_, key);
        auto *item = new QListWidgetItem(
            art ? symbolIcon(*art, 40) : QIcon(), text(s, "title"), list_);
        item->setData(Qt::UserRole, QString::fromStdString(key));
        item->setToolTip(QString::fromStdString(key));
        if (key == current_)
            list_->setCurrentItem(item);
    }
    if (!list_->currentItem() && list_->count() > 0)
        list_->setCurrentRow(0);
    ok_->setEnabled(list_->count() > 0);
}

void SymbolChooser::addLibrary()
{
    // A folder of the user's: added to the core, kept in the settings;
    // what could not be read is said. The self test gives it.
    QString path = property("libraryPath").toString();
    setProperty("libraryPath", QVariant());
    if (path.isEmpty())
        path = QFileDialog::getExistingDirectory(
            this, tr("A folder of SVG symbols"));
    if (path.isEmpty())
        return;
    const auto r = core_.run("library.add", {{"path", path.toStdString()}});
    if (!r)
        return;
    QStringList kept = savedLibraries();
    if (!kept.contains(path))
        saveLibraries(kept << path);
    QString told = tr("%1: %n symbol(s) added", nullptr,
                      (*r)["symbols"].get<int>())
                       .arg(text(*r, "name"));
    for (const json &f : (*r)["refused"])
        told += "\n" + tr("%1 left out: %2")
                           .arg(text(f, "file"), text(f, "reason"));
    note_->setText(told);
    showLibrary(text(*r, "name"));
}

void SymbolChooser::removeLibrary()
{
    const QString name = library_->currentData().toString();
    if (!core_.run("library.remove", {{"name", name.toStdString()}}))
        return;
    QStringList kept = savedLibraries();
    for (const json &l : libraries_)
        if (text(l, "name") == name)
            kept.removeAll(text(l, "path"));
    saveLibraries(kept);
    note_->setText(
        tr("%1 removed; drawings keep their copies of its symbols")
            .arg(name));
    showLibrary(QString());
}

void SymbolChooser::showLibrary(const QString &name)
{
    const QString was = category();
    read();
    fillLibraries(name);
    fillCategories(was);
    fillSymbols();
}

std::optional<std::string> SymbolChooser::chosen() const
{
    const QListWidgetItem *item = list_->currentItem();
    if (!item)
        return std::nullopt;
    return item->data(Qt::UserRole).toString().toStdString();
}

// @impl 0f87-6b1c-3f2d-be22
std::optional<std::string>
chooseSymbol(QWidget *parent, Core &core, const std::string &current,
             const std::function<void(QDialog &)> &shown)
{
    SymbolChooser dialog(parent, core, current);
    if (shown)
        shown(dialog);
    if (dialog.exec() != QDialog::Accepted)
        return std::nullopt;
    return dialog.chosen();
}
