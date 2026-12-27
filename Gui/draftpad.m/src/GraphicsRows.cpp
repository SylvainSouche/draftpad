// The parameter editor's Graphics rows: color, line, width, point symbol,
// marker annotation.
#include "ParamPanel.h"

#include "Palette.h"
#include "Styles.h"
#include "SymbolChooser.h"
#include "Symbols.h"

#include <QColorDialog>
#include <QComboBox>
#include <QMenu>
#include <QPainter>
#include <QToolButton>

using json = nlohmann::json;

namespace {

QString numberText(const json &v)
{
    return QString::number(v.get<double>(), 'g', 10);
}

/// A flat button with an icon and a text, as a value.
QToolButton *flatButton(const char *name)
{
    auto *b = new QToolButton;
    b->setObjectName(name);
    b->setAutoRaise(true);
    b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    return b;
}

QIcon swatch(const QColor &color)
{
    QPixmap square(14, 14);
    square.fill(color);
    QPainter p(&square);
    p.setPen(palette::disabled);
    p.drawRect(0, 0, 13, 13);
    p.end();
    return QIcon(square);
}

} // namespace

// @impl 0f87-6b1c-26e7-7408
void ParamPanel::graphicsRows(const std::vector<const Shape *> &shapes)
{
    bool points = false, lines = false;
    for (const Shape *s : shapes) {
        styled_.push_back(s->id);
        (s->kind == Shape::Kind::Point ? points : lines) = true;
    }
    // A setting the features share; nothing when they differ, null when
    // none has it.
    auto common = [&shapes](const char *key) -> Common {
        auto of = [key](const Shape *s) {
            return s->data.value("style", json::object())
                .value(key, json());
        };
        const json first = of(shapes.front());
        for (const Shape *s : shapes)
            if (of(s) != first)
                return std::nullopt;
        return first;
    };
    addSection(tr("Graphics"));
    colorRow(*shapes.front(), common("color"));
    if (lines)
        patternRow("line", tr("line"), false, common("line"));
    numberRow("width", tr("width"), common("width"));
    if (!points)
        return;
    const Common point = common("point");
    patternRow("point", tr("point"), true, point);
    // @impl 0f87-6b1c-3f2d-be22
    if (point && *point == "svg") {
        addRow(tr("marker"));
        connect(symbolButton("markerButton", common("marker")),
                &QToolButton::clicked, this, &ParamPanel::chooseMarker);
    }
    numberRow("size", tr("size"), common("size"));
    annotationRows(common("annotation"));
}

void ParamPanel::colorRow(const Shape &first, const Common &color)
{
    // A swatch; a click picks another, its menu resets it.
    const bool own = color && color->is_string();
    const QColor shown =
        own ? QColor(QString::fromStdString(color->get<std::string>()))
            : Styles::current().of(Medium::Screen, entityOf(first)).color;
    addRow(tr("color"));
    QToolButton *button = flatButton("colorButton");
    button->setIcon(swatch(shown));
    button->setText(!color ? tr("mixed")
                    : own  ? shown.name()
                           : tr("default"));
    button->setPopupMode(QToolButton::MenuButtonPopup);
    auto *menu = new QMenu(button);
    menu->addAction(tr("Default"), this,
                    [this] { setStyle("color", nullptr); });
    button->setMenu(menu);
    connect(button, &QToolButton::clicked, this, [this, shown] {
        const QColor picked =
            QColorDialog::getColor(shown, this, tr("Color"));
        if (picked.isValid())
            setStyle("color", picked.name().toStdString());
    });
    setLastWidget(button);
}

void ParamPanel::patternRow(const char *key, const QString &label, bool point,
                            const Common &now)
{
    // A list of patterns or symbols, each drawn; none chosen when the
    // features differ.
    const auto &known =
        point ? graphics::pointChoices() : graphics::lineChoices();
    Choices choices;
    for (const auto &[value, name] : known)
        choices.push_back({value, tr(name)});
    const QString current =
        !now              ? "mixed"
        : now->is_string() ? QString::fromStdString(now->get<std::string>())
                           : QString("");
    QComboBox *box = addChoice(
        label, qPrintable(QString(key) + "Box"), choices, current,
        [this, key](const std::string &v) {
            // @impl 0f87-6b1c-3f2d-be22
            if (std::string(key) == "point" && v == "svg")
                chooseMarker();
            else
                setStyle(key, v.empty() ? json() : json(v));
        });
    for (int i = 0; i < box->count(); ++i)
        box->setItemIcon(i, graphics::choiceIcon(
                                point, box->itemData(i).toString()));
}

void ParamPanel::numberRow(const char *key, const QString &label,
                           const Common &now)
{
    // Typed; cleared, the default.
    const QString text = !now               ? QString()
                         : now->is_number() ? numberText(*now)
                                            : tr("default");
    addRow(label, text, QString("style:") + key);
}

// @impl 0f87-6b1c-3f2d-be22
void ParamPanel::annotationRows(const Common &an)
{
    // The marker annotation: a check box; checked, its settings.
    addCheck(tr("annotation"), "annot:on",
             !an               ? Qt::PartiallyChecked
             : an->is_object() ? Qt::Checked
                               : Qt::Unchecked)
        ->setToolTip(tr("A symbol drawn next to the point"));
    if (!an || !an->is_object())
        return;
    addRow(tr("symbol"));
    connect(symbolButton("annotationButton", json(an->value("symbol", ""))),
            &QToolButton::clicked, this, [this] { chooseAnnotation(false); });
    const json offset = an->value("offset", json::array({0, 0}));
    addRow(tr("offset x"), numberText(offset[0]), "annot:x");
    addRow(tr("offset y"), numberText(offset[1]), "annot:y");
    addChoice(tr("in"), "annotationUnitBox",
              {{"px", tr("pixels")},
               {"drawing", tr("drawing units (%1)").arg(core_.unit())}},
              QString::fromStdString(an->value("unit", "px")),
              [this](const std::string &unit) {
                  json a = currentAnnotation();
                  a["unit"] = unit;
                  setAnnotation(a);
              });
    addRow(tr("symbol size"), numberText(an->value("size", 24.0)),
           "annot:size");
    addCheck(tr("leader"), "annot:leader",
             an->value("leader", false) ? Qt::Checked : Qt::Unchecked);
}

QToolButton *ParamPanel::symbolButton(const char *name, const Common &key)
{
    // Its picture and title; a click changes it.
    QToolButton *b = flatButton(name);
    const SymbolArt *art =
        key && key->is_string() ? symbolArt(core_, *key) : nullptr;
    if (art) {
        const QString id = QString::fromStdString(*key);
        b->setIcon(symbolIcon(*art, 16));
        b->setText(art->title.isEmpty() ? id : art->title);
        b->setToolTip(id);
    } else {
        b->setText(key ? tr("choose...") : tr("mixed"));
    }
    setLastWidget(b);
    return b;
}

// --- edits -----------------------------------------------------------

void ParamPanel::setStyle(const char *key, json value)
{
    core_.run("feature.style",
              {{"ids", styled_}, {"style", {{key, std::move(value)}}}});
}

bool ParamPanel::editStyle(const QString &key, const QTableWidgetItem &item)
{
    // A width or a size; cleared, the default.
    const QString text = item.text().trimmed();
    bool number = false;
    const double v = text.toDouble(&number);
    json value;
    if (number)
        value = v;
    else if (!text.isEmpty() && text != tr("default"))
        value = text.toStdString();
    return core_
        .run("feature.style", {{"ids", styled_},
                               {"style", {{key.toStdString(), value}}}})
        .has_value();
}

// @impl 0f87-6b1c-3f2d-be22
bool ParamPanel::editAnnotation(const QString &what,
                                const QTableWidgetItem &item)
{
    // On or off, its leader, its numbers.
    const bool checked = item.checkState() == Qt::Checked;
    if (what == "on") {
        if (checked)
            chooseAnnotation(true);
        else
            setAnnotation(nullptr);
        return true;
    }
    json a = currentAnnotation();
    if (what == "leader") {
        a["leader"] = checked;
        setAnnotation(a);
        return true;
    }
    bool number = false;
    const double v = item.text().trimmed().toDouble(&number);
    if (!number)
        return false;
    if (what == "size") {
        a["size"] = v;
    } else {
        json offset = a.value("offset", json::array({0, 0}));
        offset[what == "x" ? 0 : 1] = v;
        a["offset"] = offset;
    }
    setAnnotation(a);
    return true;
}

json ParamPanel::currentAnnotation() const
{
    const Shape *s = styled_.empty() ? nullptr : core_.shape(styled_[0]);
    const json a = s ? s->data.value("style", json::object())
                           .value("annotation", json::object())
                     : json::object();
    return a.is_object() ? a : json::object();
}

void ParamPanel::setAnnotation(const json &annotation)
{
    if (!core_.run("feature.style",
                   {{"ids", styled_},
                    {"style", {{"annotation", annotation}}}}))
        rebuild();
}

void ParamPanel::chooseMarker()
{
    const std::vector<std::string> ids = styled_;
    const Shape *s = ids.empty() ? nullptr : core_.shape(ids[0]);
    const std::optional<std::string> key = chooseSymbol(
        this, core_, s ? s->graphics.marker : "", symbolChooserShown);
    if (!key || !core_.run("feature.style",
                           {{"ids", ids},
                            {"style", {{"point", "svg"}, {"marker", *key}}}}))
        rebuild(); // as it was
}

void ParamPanel::chooseAnnotation(bool fresh)
{
    json a = currentAnnotation();
    if (fresh)
        a = {{"offset", {16, 16}},
             {"unit", "px"},
             {"size", 24},
             {"leader", false}};
    const std::optional<std::string> key = chooseSymbol(
        this, core_, a.value("symbol", ""), symbolChooserShown);
    if (!key) {
        rebuild();
        return;
    }
    a["symbol"] = *key;
    setAnnotation(a);
}
