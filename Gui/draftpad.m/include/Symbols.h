/// @file Symbols.h
/// Symbols in the GUI: drawn from what the core reads of their SVG,
/// chosen from the libraries in a dialog, the user's libraries kept in
/// the settings.
#pragma once

#include <QColor>
#include <QIcon>
#include <QPainterPath>
#include <QPointF>
#include <QRectF>
#include <QString>

#include <functional>
#include <optional>
#include <string>
#include <vector>

class Core;
class QDialog;
class QPainter;
class QWidget;

// @impl 0f87-6b1c-3f2d-be22
/// A symbol as the GUI draws it, in the symbol's own units.
struct SymbolArt {
    struct Part {
        QPainterPath path;
        bool stroke = false;
        bool fill = false;
        double width = 1;
    };
    QRectF box; ///< Its view box; its center is where it is placed.
    QRectF ink; ///< What it draws, strokes included: where a leader ends.
    QString title;
    std::vector<Part> parts;
};

/// The art of a symbol: the drawing's copy, else a library's; null when
/// there is no such symbol. Kept once read.
const SymbolArt *symbolArt(Core &core, const std::string &key);

/// Draws a symbol centered at c, its view box's larger side size long,
/// in a color; its strokes at least minWidth pixels wide.
void drawSymbol(QPainter &p, const SymbolArt &art, QPointF c, double size,
                const QColor &color, double minWidth = 1);

/// A symbol's picture, size pixels square, in the text's color.
QIcon symbolIcon(const SymbolArt &art, int size);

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
