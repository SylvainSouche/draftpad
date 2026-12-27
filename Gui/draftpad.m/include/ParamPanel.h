/// @file ParamPanel.h
/// The parameter editor: the fields, the graphics and the attributes of
/// what is selected, a row each. Each edit is a command of the core.
#pragma once

#include "Core.h"
#include "ToolController.h"

#include <QTableWidget>

#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

class QComboBox;
class QDialog;
class QToolButton;
class WatchedDelegate;

/// The parameter editor of the selected feature.
class ParamPanel : public QTableWidget {
    Q_OBJECT
public:
    using Shape = ::Shape; ///< The core's, not QFrame's.

    ParamPanel(Core &core, ToolController &tools, QWidget *parent = nullptr);

    /// Shows the selection as it is now.
    void rebuild();
    /// Lets the user click a new input for the selected feature's
    /// input at this index, in the view (a double click on its row).
    void replaceInput(int index);
    /// An attribute's value as shown: a length with the drawing's unit,
    /// an angle in degrees, a boolean yes or no.
    QString attributeText(const nlohmann::json &attribute) const;

    /// Called with the new attribute dialog before it shows (the self
    /// test fills it in and closes it).
    std::function<void(QDialog &)> attributeDialogShown;
    /// Likewise with the symbol chooser.
    std::function<void(QDialog &)> symbolChooserShown;

signals:
    /// What the user is to know, or to do, for the status bar.
    void feedback(const QString &text);
    void prompt(const QString &text);

private:
    /// Values and what the user sees for them, for a drop-down.
    using Choices = std::vector<std::pair<QString, QString>>;

    // Rows. What a cell changes when edited is kept in it: "name",
    // "param:<name>", "attr:<name>"... (nothing: read-only).
    QTableWidgetItem *addRow(const QString &label,
                             const QString &value = QString(),
                             const QString &edits = QString());
    /// A section's title, across both columns unless the value column is
    /// to hold buttons.
    void addSection(const QString &title, bool span = true);
    /// A check box as a value.
    QTableWidgetItem *addCheck(const QString &label, const QString &edits,
                               Qt::CheckState state);
    /// A drop-down as a value; chosen is called with the one picked.
    QComboBox *addChoice(const QString &label, const char *name,
                         const Choices &choices, const QString &current,
                         std::function<void(const std::string &)> chosen);
    /// Puts a widget as the value of the last row.
    void setLastWidget(QWidget *widget);

    // The feature's fields (ParamPanel.cpp).
    void featureRows(const Shape &s);
    void identityRows(const Shape &s);
    void inputRows(const Shape &s);
    void propRow(const Shape &s, const std::string &key,
                 const nlohmann::json &value);
    void resultRows(const Shape &s);
    /// An anonymous point's rows, grayed: editing one makes it real.
    void grayRows();

    // Its graphics (GraphicsRows.cpp).
    using Common = std::optional<nlohmann::json>;
    void graphicsRows(const std::vector<const Shape *> &shapes);
    void colorRow(const Shape &first, const Common &color);
    void patternRow(const char *key, const QString &label, bool point,
                    const Common &now);
    void numberRow(const char *key, const QString &label, const Common &now);
    void annotationRows(const Common &annotation);
    QToolButton *symbolButton(const char *name, const Common &key);
    /// Sets a key of the style of the features; null: the default.
    void setStyle(const char *key, nlohmann::json value);
    /// The marker annotation of the first feature the Graphics rows
    /// change, an object (empty if none).
    nlohmann::json currentAnnotation() const;
    /// Sets the marker annotation of those features; null removes it.
    void setAnnotation(const nlohmann::json &annotation);
    /// Asks for their marker symbol, and draws them so.
    void chooseMarker();
    /// Asks for their annotation's symbol: for a new annotation, with
    /// the usual offset and size.
    void chooseAnnotation(bool fresh);

    // Its attributes (AttributeRows.cpp).
    void attributeRows(const Shape &s);
    void attributeRow(const nlohmann::json &attribute);
    /// Asks for a new attribute of the selected feature, and adds it.
    void addAttribute();
    /// The attribute of the current row, empty if none.
    QString currentAttribute() const;
    void attributeMenu(QPoint at);

    // Edits.
    void edited(QTableWidgetItem *item);
    // Each does the edits of a kind; false when the core refused, and
    // the panel is to show what is.
    bool editAttribute(const QString &edits, const QTableWidgetItem &item);
    bool editAnnotation(const QString &what, const QTableWidgetItem &item);
    bool editStyle(const QString &key, const QTableWidgetItem &item);
    bool editFeature(const QString &edits, const QTableWidgetItem &item);
    /// Ends the replacing of an input: given one, or up.
    void setInput(std::string id, std::size_t at, nlohmann::json input);
    void stopReplacing();

    Core &core_;
    ToolController &tools_;
    WatchedDelegate *watch_;
    /// The features the Graphics rows change.
    std::vector<std::string> styled_;
    bool filling_ = false;   ///< Rows are changed by code, not the user.
    bool replacing_ = false; ///< The tools' picker is replaceInput's.
};
