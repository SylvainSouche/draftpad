// The parameter editor: its rows, the fields of a feature, and what an
// edit of each kind changes.
#include "ParamPanel.h"

#include "MainWindow.h"
#include "Palette.h"
#include "Walls.h"
#include "WatchedDelegate.h"

#include <QComboBox>
#include <QHeaderView>
#include <QToolButton>

#include <algorithm>

using json = nlohmann::json;

namespace {

QString valueText(const json &v)
{
    if (v.is_number_float())
        return QString::number(v.get<double>(), 'g', 10);
    if (v.is_string())
        return QString::fromStdString(v.get<std::string>());
    return QString::fromStdString(v.dump());
}

/// What was typed: a number, or a text the core reads ("1.5 cm").
json typed(const QString &text)
{
    bool number = false;
    const double v = text.toDouble(&number);
    return number ? json(v) : json(text.toStdString());
}

/// Whether a feature has graphics of its own to edit.
bool styleable(const Shape &s)
{
    return s.role == "geometry" || s.role == "guide";
}

} // namespace

ParamPanel::ParamPanel(Core &core, ToolController &tools, QWidget *parent)
    : QTableWidget(0, 2, parent), core_(core), tools_(tools),
      watch_(new WatchedDelegate(this))
{
    setHorizontalHeaderLabels({tr("Parameter"), tr("Value")});
    horizontalHeader()->setStretchLastSection(true);
    verticalHeader()->hide();
    setEditTriggers(QAbstractItemView::DoubleClicked |
                    QAbstractItemView::EditKeyPressed |
                    QAbstractItemView::AnyKeyPressed);
    connect(this, &QTableWidget::itemChanged, this, &ParamPanel::edited);
    // @impl 0f87-6b1c-26e7-0de1
    setContextMenuPolicy(Qt::CustomContextMenu);
    connect(this, &QWidget::customContextMenuRequested, this,
            &ParamPanel::attributeMenu);
    connect(this, &QTableWidget::currentCellChanged, this, [this] {
        if (auto *b = findChild<QToolButton *>("removeAttribute"))
            b->setEnabled(!currentAttribute().isEmpty());
    });
    connect(this, &QTableWidget::cellDoubleClicked, this,
            [this](int r, int c) {
                const QTableWidgetItem *i = item(r, 1);
                const QString edits =
                    i ? i->data(Qt::UserRole).toString() : QString();
                if (c == 1 && edits.startsWith("ref:"))
                    replaceInput(edits.mid(4).toInt());
            });
    // Escape, or another selection, gives up replacing an input.
    connect(&tools_, &ToolController::escaped, this,
            &ParamPanel::stopReplacing);
    connect(&core_, &Core::selectionChanged, this,
            &ParamPanel::stopReplacing);
    connect(&core_, &Core::selectionChanged, this, &ParamPanel::rebuild);
    connect(&core_, &Core::changed, this, &ParamPanel::rebuild);
}

// --- rows ------------------------------------------------------------

QTableWidgetItem *ParamPanel::addRow(const QString &label, const QString &v,
                                     const QString &edits)
{
    const int r = rowCount();
    insertRow(r);
    auto *key = new QTableWidgetItem(label);
    key->setFlags(key->flags() & ~Qt::ItemIsEditable);
    auto *value = new QTableWidgetItem(v);
    value->setData(Qt::UserRole, edits);
    value->setData(Qt::UserRole + 1, v);
    if (edits.isEmpty()) {
        value->setFlags(value->flags() & ~Qt::ItemIsEditable);
        value->setForeground(Qt::darkGray);
    }
    setItem(r, 0, key);
    setItem(r, 1, value);
    return value;
}

void ParamPanel::addSection(const QString &title, bool span)
{
    const int r = rowCount();
    insertRow(r);
    auto *name = new QTableWidgetItem(title);
    QFont f = name->font();
    f.setBold(true);
    name->setFont(f);
    name->setFlags(Qt::ItemIsEnabled);
    setItem(r, 0, name);
    auto *rest = new QTableWidgetItem;
    rest->setFlags(Qt::ItemIsEnabled);
    setItem(r, 1, rest);
    if (span)
        setSpan(r, 0, 1, 2);
}

QTableWidgetItem *ParamPanel::addCheck(const QString &label,
                                       const QString &edits,
                                       Qt::CheckState state)
{
    QTableWidgetItem *box = addRow(label, QString(), edits);
    box->setFlags((box->flags() | Qt::ItemIsUserCheckable) &
                  ~Qt::ItemIsEditable);
    box->setCheckState(state);
    return box;
}

QComboBox *
ParamPanel::addChoice(const QString &label, const char *name,
                      const Choices &choices, const QString &current,
                      std::function<void(const std::string &)> chosen)
{
    addRow(label);
    auto *box = new QComboBox;
    box->setObjectName(name);
    box->setFrame(false);
    for (const auto &[value, text] : choices)
        box->addItem(text, value);
    box->setCurrentIndex(box->findData(current));
    connect(box, &QComboBox::activated, this,
            [box, chosen = std::move(chosen)](int i) {
                chosen(box->itemData(i).toString().toStdString());
            });
    setLastWidget(box);
    return box;
}

void ParamPanel::setLastWidget(QWidget *widget)
{
    setCellWidget(rowCount() - 1, 1, widget);
}

// --- the selection's rows --------------------------------------------

// @impl 0f87-6b19-b088-ecd0
void ParamPanel::rebuild()
{
    if (watch_->applying()) {
        QMetaObject::invokeMethod(this, &ParamPanel::rebuild,
                                  Qt::QueuedConnection);
        return;
    }
    filling_ = true;
    setRowCount(0);
    clearSpans();
    styled_.clear();
    std::vector<const Shape *> shapes;
    for (const std::string &id : core_.selection())
        if (const Shape *s = core_.shape(id))
            shapes.push_back(s);
    // @impl 0f87-6b1c-26e7-7408
    // Several features, all geometry or guides: their graphics.
    const bool alike = std::all_of(
        shapes.begin(), shapes.end(), [](const Shape *s) {
            return !Core::isFrame(s->id) && styleable(*s);
        });
    if (core_.selection().size() == 1 && !shapes.empty()) {
        featureRows(*shapes.front());
    } else if (shapes.size() > 1 && alike) {
        addSection(tr("%n features", nullptr, int(shapes.size())));
        graphicsRows(shapes);
    }
    filling_ = false;
}

void ParamPanel::featureRows(const Shape &s)
{
    identityRows(s);
    if (Core::isFrame(s.id))
        return;
    inputRows(s);
    const json &f = s.data;
    const json &names = f.value("paramNames", json::array());
    const json &values = f.value("params", json::array());
    for (std::size_t i = 0; i < values.size(); ++i) {
        const QString n = i < names.size() ? valueText(names[i])
                                           : QString::number(i);
        addRow(n, valueText(values[i]), "param:" + n);
    }
    // A copy: items() of a temporary would outlive it.
    const json props = f.value("props", json::object());
    for (const auto &[key, value] : props.items())
        propRow(s, key, value);
    resultRows(s);
    if (s.anonymous)
        grayRows();
    if (styleable(s))
        graphicsRows({&s});
    attributeRows(s);
}

void ParamPanel::identityRows(const Shape &s)
{
    const bool frame = Core::isFrame(s.id);
    if (!s.anonymous) // the frame's names are fixed
        addRow(tr("name"), s.name, frame ? "" : "name");
    addRow(tr("type"), s.type);
    // @impl 0f87-6b19-fa5e-d130
    // The layer, among those of its tab.
    const TabInfo *tab = frame ? nullptr : core_.tabOfLayer(s.layer);
    if (!tab)
        return;
    Choices layers;
    for (const LayerInfo &l : tab->layers)
        layers.push_back({QString::fromStdString(l.id),
                          MainWindow::displayName(l.name)});
    addChoice(tr("layer"), "layerBox", layers, QString::fromStdString(s.layer),
              [this, id = s.id](const std::string &layer) {
                  const Shape *now = core_.shape(id);
                  if (now && now->layer != layer)
                      core_.run("feature.set",
                                {{"id", id}, {"layer", layer}});
              });
}

// @impl 0f87-6b1a-50e3-7276
void ParamPanel::inputRows(const Shape &s)
{
    // A double click lets the user click another one.
    const json refs = s.data.value("refs", json::array());
    for (std::size_t i = 0; i < refs.size(); ++i) {
        const json &r = refs[i];
        const Shape *in = r.is_string() ? core_.shape(r) : nullptr;
        QString text = valueText(r);
        if (in && in->anonymous)
            text = tr("point at %1, %2").arg(in->a.x()).arg(in->a.y());
        else if (in)
            text = in->label();
        QTableWidgetItem *v = addRow(tr("input %1").arg(i + 1), text,
                                     "ref:" + QString::number(i));
        v->setFlags(v->flags() & ~Qt::ItemIsEditable);
        v->setToolTip(tr("Double-click, then click its new input in the "
                         "view"));
    }
}

void ParamPanel::propRow(const Shape &s, const std::string &key,
                         const json &value)
{
    const QString name = QString::fromStdString(key);
    auto set = [this, id = s.id, key](const std::string &to) {
        core_.run("feature.set", {{"id", id}, {"props", {{key, to}}}});
    };
    // @impl 0f87-6b19-b5f8-da85
    // The constraint flag is a check box; a value and a text are typed.
    if (key == "constraint" && value.is_boolean()) {
        addCheck(name, "flag:constraint",
                 value.get<bool>() ? Qt::Checked : Qt::Unchecked);
    } else if (key == "value" && s.role == "annotation" &&
               s.data.contains("measure")) {
        // @impl 0f87-6b21-2140-d6f3
        // What it measures, below: not a value to edit.
    } else if (s.isOpening() && key == "from") {
        // @impl 0f87-6b23-d30e-854b
        addChoice(tr("position from"), "fromBox", walls::choices(key),
                  valueText(value), [this, id = s.id](const std::string &to) {
                      core_.run("geometry.measureOpening",
                                {{"id", id}, {"from", to}});
                  });
    } else if (s.isOpening() && !walls::choices(key).empty()) {
        // A door's hinge and swing are nothing to the others.
        const bool door = key == "hinge" || key == "swing";
        if (door && s.prop("kind") != "door")
            return;
        addChoice(name, qPrintable(name + "Box"), walls::choices(key),
                  valueText(value), set);
    } else if (key == "side" && s.isWall()) {
        // @impl 0f87-6b22-88ef-7110
        // A wall's side of its line.
        addChoice(tr("position"), "sideBox", walls::sides(),
                  valueText(value), set);
    } else if (key == "value" || key == "text" || key == "width") {
        addRow(name, valueText(value), "prop:" + name);
    } else {
        addRow(name, valueText(value));
    }
}

void ParamPanel::resultRows(const Shape &s)
{
    // What a feature is built on shows through its vertices.
    const json &f = s.data;
    const json vertices = f.value("vertices", json::object());
    std::vector<std::string> order = {"start", "end", "center"};
    for (const auto &[k, v] : vertices.items())
        if (std::find(order.begin(), order.end(), k) == order.end() &&
            k != "middle")
            order.push_back(k);
    for (const std::string &k : order)
        if (vertices.contains(k))
            addRow(QString::fromStdString(k),
                   valueText(vertices[k][0]) + ", " +
                       valueText(vertices[k][1]));
    if (!s.problem.isEmpty())
        addRow(tr("problem"), s.problem)->setForeground(palette::over);
    if (f.contains("measure"))
        addRow(tr("measure"), valueText(f["measure"]));
    if (f.contains("state"))
        addRow(tr("state"), valueText(f["state"]));
}

// @impl 0f87-6b1a-4b77-d8f3
void ParamPanel::grayRows()
{
    for (int r = 0; r < rowCount(); ++r) {
        item(r, 0)->setForeground(Qt::gray);
        item(r, 1)->setForeground(Qt::gray);
        item(r, 1)->setToolTip(tr("An anonymous point: changing it makes "
                                  "it a named point"));
    }
}

// --- edits -----------------------------------------------------------

void ParamPanel::edited(QTableWidgetItem *item)
{
    if (filling_ || core_.selection().empty())
        return;
    const QString edits = item->data(Qt::UserRole).toString();
    const QString before = item->data(Qt::UserRole + 1).toString();
    const bool check = item->flags() & Qt::ItemIsUserCheckable;
    if (edits.isEmpty() || (!check && item->text().trimmed() == before))
        return;
    bool done = true;
    if (edits.startsWith("attr"))
        done = editAttribute(edits, *item);
    else if (edits.startsWith("annot:"))
        done = editAnnotation(edits.mid(6), *item);
    else if (edits.startsWith("style:"))
        done = editStyle(edits.mid(6), *item);
    else
        done = editFeature(edits, *item);
    if (!done)
        rebuild(); // back to what it is
}

bool ParamPanel::editFeature(const QString &edits,
                             const QTableWidgetItem &item)
{
    const QString text = item.text().trimmed();
    json p = {{"id", core_.selection().front()}};
    if (edits == "flag:constraint") {
        p["props"] = {{"constraint", item.checkState() == Qt::Checked}};
    } else if (edits.startsWith("prop:")) {
        // A value as typed; a text as is.
        const std::string key = edits.mid(5).toStdString();
        const bool value = key == "value" || key == "width";
        p["props"] = {
            {key, value ? typed(text) : json(text.toStdString())}};
        // @impl 0f87-6b21-2140-d6f3
        // A value that cannot hold would stop every later change.
        p["strict"] = true;
    } else if (edits == "name") {
        p["name"] = text.toStdString();
    } else { // "param:"
        p["params"] = {{edits.mid(6).toStdString(), typed(text)}};
    }
    return core_.run("feature.set", p).has_value();
}

// --- an input replaced -----------------------------------------------

namespace {

/// What an input can be replaced by: an arc for a circle, a place for a
/// point.
Shape::Kind replaceableBy(const Shape *s)
{
    if (!s)
        return Shape::Kind::Point;
    return s->kind == Shape::Kind::Arc ? Shape::Kind::Circle : s->kind;
}

} // namespace

// @impl 0f87-6b1a-50e3-7276
void ParamPanel::replaceInput(int index)
{
    if (core_.selection().size() != 1)
        return;
    const std::string id = core_.selection().front();
    const Shape *s = core_.shape(id);
    if (!s || !s->data.contains("refs") ||
        index >= int(s->data["refs"].size()))
        return;
    const std::size_t at = std::size_t(index);
    const json old = s->data["refs"][at];
    Shape::Kind kind =
        replaceableBy(old.is_string() ? core_.shape(old) : nullptr);
    if (old.is_object() && old.contains("frame")) // the origin, an axis
        kind = old["frame"] == "origin" ? Shape::Kind::Point
                                        : Shape::Kind::Line;
    const QString what = kind == Shape::Kind::Point ? tr("a point, or a place")
                         : kind == Shape::Kind::Line
                             ? tr("a line")
                             : tr("a circle or an arc");
    emit prompt(tr("Click its new input: %1; Escape cancels").arg(what));
    replacing_ = true;
    tools_.picker = [=, this](const ToolController::Pick &k) {
        json input;
        const Shape *clicked = core_.shape(k.feature);
        if (kind == Shape::Kind::Point)
            input = k.point;
        else if (clicked && replaceableBy(clicked) == kind &&
                 clicked->id != id)
            input = Core::refOf(clicked->id);
        if (input.is_null()) {
            emit feedback(tr("Click %1").arg(what));
            return;
        }
        setInput(id, at, input); // which ends this lambda's life
    };
}

void ParamPanel::setInput(std::string id, std::size_t at, json input)
{
    stopReplacing();
    const Shape *now = core_.shape(id);
    if (!now)
        return;
    json refs = now->data.value("refs", json::array());
    refs[at] = std::move(input);
    core_.run("feature.set", {{"id", id}, {"refs", refs}});
    rebuild();
}

void ParamPanel::stopReplacing()
{
    if (!replacing_)
        return;
    replacing_ = false;
    tools_.picker = nullptr;
    emit prompt(QString());
}
