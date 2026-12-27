// The parameter editor's Attributes rows: the fields the user adds to a
// feature.
#include "ParamPanel.h"

#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QToolButton>

#include <set>

using json = nlohmann::json;

namespace {

/// What the user calls an attribute type.
const std::vector<std::pair<const char *, const char *>> kTypes = {
    {"integer", QT_TRANSLATE_NOOP("ParamPanel", "integer")},
    {"real", QT_TRANSLATE_NOOP("ParamPanel", "real number")},
    {"length", QT_TRANSLATE_NOOP("ParamPanel", "length")},
    {"angle", QT_TRANSLATE_NOOP("ParamPanel", "angle")},
    {"boolean", QT_TRANSLATE_NOOP("ParamPanel", "yes/no")},
    {"text", QT_TRANSLATE_NOOP("ParamPanel", "text")}};

QString typeName(const std::string &type)
{
    for (const auto &[t, name] : kTypes)
        if (type == t)
            return QCoreApplication::translate("ParamPanel", name);
    return QString::fromStdString(type);
}

} // namespace

// @impl 0f87-6b1c-26e7-0de1
QString ParamPanel::attributeText(const json &a) const
{
    const std::string type = a.value("type", "");
    const json &v = a.contains("value") ? a["value"] : json();
    if (type == "boolean")
        return v.is_boolean() && v.get<bool>() ? tr("yes") : tr("no");
    if (v.is_string())
        return QString::fromStdString(v.get<std::string>());
    if (v.is_number_integer())
        return QString::number(v.get<std::int64_t>());
    if (!v.is_number())
        return QString::fromStdString(v.dump());
    QString n = QString::number(v.get<double>(), 'g', 10);
    if (type == "length")
        return n + " " + core_.unit();
    if (type == "angle")
        return n + QChar(0x00b0);
    return n;
}

// @impl 0f87-6b1c-26e7-0de1
void ParamPanel::attributeRows(const Shape &s)
{
    if (Core::isFrame(s.id))
        return;
    // The title, with buttons to add one and remove the current one.
    addSection(tr("Attributes"), false);
    auto *buttons = new QWidget;
    auto *layout = new QHBoxLayout(buttons);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(2);
    auto *add = new QToolButton;
    add->setObjectName("addAttribute");
    add->setText(tr("Add..."));
    add->setToolTip(tr("Adds an attribute of your own to %1")
                        .arg(s.label()));
    add->setAutoRaise(true);
    connect(add, &QToolButton::clicked, this, &ParamPanel::addAttribute);
    auto *remove = new QToolButton;
    remove->setObjectName("removeAttribute");
    remove->setText(tr("Remove"));
    remove->setToolTip(tr("Removes the attribute of the current row"));
    remove->setAutoRaise(true);
    remove->setEnabled(false);
    const std::string id = s.id;
    connect(remove, &QToolButton::clicked, this, [this, id] {
        QString name = currentAttribute();
        if (!name.isEmpty())
            core_.run("attribute.delete",
                      {{"id", id}, {"name", name.toStdString()}});
    });
    layout->addWidget(add);
    layout->addWidget(remove);
    layout->addStretch();
    setLastWidget(buttons);
    for (const json &a : s.data.value("attributes", json::array()))
        attributeRow(a);
}

void ParamPanel::attributeRow(const json &a)
{
    // Its name and its value edited in place; a yes/no a check box.
    const QString name = QString::fromStdString(a.value("name", ""));
    const std::string type = a.value("type", "");
    QTableWidgetItem *value =
        type == "boolean"
            ? addCheck(name, "attrbool:" + name,
                       a.value("value", false) ? Qt::Checked : Qt::Unchecked)
            : addRow(name, attributeText(a), "attr:" + name);
    QTableWidgetItem *key = item(value->row(), 0);
    key->setFlags(key->flags() | Qt::ItemIsEditable);
    key->setData(Qt::UserRole, "attrname:" + name);
    key->setData(Qt::UserRole + 1, name);
    const QString tip =
        tr("%1, of type %2; right-click to delete it or change its type")
            .arg(name, typeName(type));
    key->setToolTip(tip);
    value->setToolTip(tip);
}

QString ParamPanel::currentAttribute() const
{
    QTableWidgetItem *key = item(currentRow(), 0);
    QString edits = key ? key->data(Qt::UserRole).toString() : QString();
    return edits.startsWith("attrname:") ? edits.mid(9) : QString();
}

// @impl 0f87-6b1c-26e7-0de1
bool ParamPanel::editAttribute(const QString &edits,
                               const QTableWidgetItem &item)
{
    // Renamed, set, checked; as typed, read by the core.
    const std::string id = core_.selection().front();
    const std::string text = item.text().trimmed().toStdString();
    const std::string name =
        edits.mid(edits.indexOf(':') + 1).toStdString();
    if (edits.startsWith("attrname:"))
        return !text.empty() &&
               core_.run("attribute.rename",
                         {{"id", id}, {"name", name}, {"to", text}});
    const bool check = edits.startsWith("attrbool:");
    const json value =
        check ? json(item.checkState() == Qt::Checked) : json(text);
    return core_
        .run("attribute.set", {{"id", id}, {"name", name}, {"value", value}})
        .has_value();
}

// @impl 0f87-6b1c-26e7-0de1
void ParamPanel::attributeMenu(QPoint at)
{
    // Delete it, change its type; add another.
    if (!findChild<QToolButton *>("addAttribute"))
        return;
    if (const QTableWidgetItem *i = itemAt(at))
        setCurrentCell(i->row(), 0);
    const std::string id = core_.selection().front();
    const std::string name = currentAttribute().toStdString();
    QMenu menu;
    if (!name.empty()) {
        menu.addAction(tr("Delete attribute %1").arg(currentAttribute()),
                       this, [this, id, name] {
                           core_.run("attribute.delete",
                                     {{"id", id}, {"name", name}});
                       });
        QMenu *types = menu.addMenu(tr("Type"));
        std::string now;
        for (const json &a :
             core_.shape(id)->data.value("attributes", json::array()))
            if (a.value("name", "") == name)
                now = a.value("type", "");
        for (const auto &[type, label] : kTypes) {
            QAction *a = types->addAction(
                tr(label), this, [this, id, name, type = type] {
                    core_.run("attribute.set",
                              {{"id", id}, {"name", name}, {"type", type}});
                });
            a->setCheckable(true);
            a->setChecked(type == now);
        }
        menu.addSeparator();
    }
    menu.addAction(tr("Add attribute..."), this, &ParamPanel::addAttribute);
    menu.exec(viewport()->mapToGlobal(at));
}

// @impl 0f87-6b1c-26e7-0de1
void ParamPanel::addAttribute()
{
    if (core_.selection().size() != 1)
        return;
    const std::string id = core_.selection().front();
    const Shape *s = core_.shape(id);
    if (!s)
        return;
    QDialog dialog(this);
    dialog.setObjectName("attributeDialog");
    dialog.setWindowTitle(tr("New attribute of %1").arg(s->label()));
    auto *form = new QFormLayout(&dialog);
    // A name not taken yet.
    std::set<std::string> taken;
    for (const json &a : s->data.value("attributes", json::array()))
        taken.insert(a.value("name", ""));
    int n = 1;
    while (taken.count("attribute" + std::to_string(n)))
        ++n;
    auto *name = new QLineEdit(QString("attribute%1").arg(n));
    name->setObjectName("attributeName");
    auto *type = new QComboBox;
    type->setObjectName("attributeType");
    for (const auto &[t, label] : kTypes)
        type->addItem(tr(label), QString(t));
    type->setCurrentIndex(5); // text
    auto *value = new QLineEdit;
    value->setObjectName("attributeValue");
    auto hint = [this, type, value] {
        const QString t = type->currentData().toString();
        value->setPlaceholderText(
            t == "integer"   ? "12"
            : t == "real"    ? "0.25"
            : t == "length"  ? "10 " + core_.unit()
            : t == "angle"   ? QString("30") + QChar(0x00b0)
            : t == "boolean" ? tr("yes or no")
                             : QString());
    };
    hint();
    connect(type, &QComboBox::currentIndexChanged, &dialog, hint);
    auto *error = new QLabel;
    error->setObjectName("attributeError");
    error->setStyleSheet("color: #c03020");
    error->setWordWrap(true);
    form->addRow(tr("Name"), name);
    form->addRow(tr("Type"), type);
    form->addRow(tr("Value"), value);
    form->addRow(error);
    auto *box =
        new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(box);
    connect(box, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    // Added, or the dialog stays and says why not.
    connect(&core_, &Core::failed, &dialog, [error](const QString &m) {
        error->setText(m);
    });
    connect(box, &QDialogButtonBox::accepted, &dialog, [&] {
        std::string n = name->text().trimmed().toStdString();
        if (taken.count(n)) {
            error->setText(tr("%1 already has an attribute %2")
                               .arg(s->label(), name->text().trimmed()));
            return;
        }
        json p = {{"id", id},
                  {"name", n},
                  {"type", type->currentData().toString().toStdString()}};
        if (!value->text().trimmed().isEmpty())
            p["value"] = value->text().trimmed().toStdString();
        if (core_.run("attribute.set", p))
            dialog.accept();
    });
    if (attributeDialogShown)
        attributeDialogShown(dialog);
    dialog.exec();
}
