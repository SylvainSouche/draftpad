/// @file SymbolChooser.h
/// A symbol chosen from the libraries in a dialog; the user's own
/// libraries are kept in the settings.
#pragma once

#include <QDialog>
#include <QStringList>

#include <nlohmann/json.hpp>

#include <functional>
#include <optional>
#include <string>

class Core;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;

// @impl 0f87-6b1c-3f2d-be22
/// The dialog: what it lists comes from library.list and symbol.list.
class SymbolChooser : public QDialog {
    Q_OBJECT
public:
    SymbolChooser(QWidget *parent, Core &core, const std::string &current);

    /// The key of the symbol selected, if one is.
    std::optional<std::string> chosen() const;

private:
    void build();
    /// Asks the core for the libraries and the symbols.
    void read();
    void fillLibraries(const QString &select);
    void fillCategories(const QString &select);
    void fillSymbols();
    /// Reads and shows everything again, on a library (all if empty).
    void showLibrary(const QString &name);
    void addLibrary();
    void removeLibrary();
    /// The category chosen, empty for all.
    QString category() const;

    Core &core_;
    std::string current_;
    nlohmann::json libraries_, symbols_;
    QComboBox *library_;
    QLineEdit *search_;
    QListWidget *categories_, *list_;
    QLabel *note_;
    QPushButton *remove_, *ok_;
};

/// Asks for a symbol from the libraries; the user can add a library of
/// their own there, or remove one. Returns its key, or nothing when
/// cancelled. shown, if given, gets the dialog before it shows (the self
/// test fills it in).
std::optional<std::string>
chooseSymbol(QWidget *parent, Core &core, const std::string &current,
             const std::function<void(QDialog &)> &shown = {});

/// Gives the core the libraries the user added in earlier sessions; the
/// folders that are gone are forgotten. Returns what could not be
/// added, a line each.
QStringList loadSymbolLibraries(Core &core);
