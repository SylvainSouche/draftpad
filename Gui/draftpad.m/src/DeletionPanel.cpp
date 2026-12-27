// What to do with the features that depend on those being deleted.
#include "DeletionPanel.h"

#include "Icons.h"

#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QVBoxLayout>

using json = nlohmann::json;

namespace {

/// The kind of input a deleted feature was: a point, a line, or a
/// circle (an arc too).
Shape::Kind kindOf(const Shape *s)
{
    if (!s)
        return Shape::Kind::Other;
    return s->kind == Shape::Kind::Arc ? Shape::Kind::Circle : s->kind;
}

QString nameOf(const Shape *s)
{
    if (!s)
        return QString();
    if (s->anonymous)
        return QObject::tr("an anonymous point");
    return s->name;
}

} // namespace

// @impl 0f87-6b1a-4b77-c275
DeletionPanel::DeletionPanel(Core &core, ToolController &tools,
                             std::string command,
                             json params, const json &conflicts,
                             QWidget *parent)
    : QDialog(parent), core_(core), tools_(tools),
      command_(std::move(command)), params_(std::move(params))
{
    setObjectName("deletionPanel");
    setWindowTitle(tr("Delete"));
    setWindowFlag(Qt::Tool);
    setAttribute(Qt::WA_DeleteOnClose);
    addConflicts(conflicts);

    auto *intro = new QLabel(
        tr("%n feature(s) depend on what is deleted. Give each one new "
           "inputs, clicked in the view, or delete it too.",
           "", int(dependents_.size())));
    intro->setWordWrap(true);
    list_ = new QListWidget;
    list_->setObjectName("dependents");
    connect(list_, &QListWidget::currentRowChanged, this,
            [this](int row) {
                if (row >= 0 && row != current_)
                    choose(row);
            });
    what_ = new QLabel;
    what_->setObjectName("dependentWhat");
    what_->setWordWrap(true);
    error_ = new QLabel;
    error_->setWordWrap(true);
    error_->setStyleSheet("color: #a0001a");
    remove_ = new QPushButton(tr("Delete It Too"));
    remove_->setObjectName("deleteDependent");
    connect(remove_, &QPushButton::clicked, this,
            &DeletionPanel::deleteCurrent);
    auto *all = new QPushButton(tr("Delete All of Them"));
    all->setObjectName("cascade");
    connect(all, &QPushButton::clicked, this, &DeletionPanel::cascade);
    auto *row = new QHBoxLayout;
    row->addWidget(remove_);
    row->addWidget(all);
    row->addStretch(1);
    auto *buttons =
        new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    ok_ = buttons->button(QDialogButtonBox::Ok);
    ok_->setText(tr("Delete"));
    connect(ok_, &QPushButton::clicked, this, &DeletionPanel::confirm);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto *v = new QVBoxLayout(this);
    v->addWidget(intro);
    v->addWidget(list_, 1);
    v->addWidget(what_);
    v->addLayout(row);
    v->addWidget(error_);
    v->addWidget(buttons);
    resize(360, 380);

    tools_.setTool(Tool::Select);
    tools_.picker = [this](const ToolController::Pick &k) { take(k); };
    refresh();
    choose(0);
}

DeletionPanel::~DeletionPanel() { tools_.picker = nullptr; }

void DeletionPanel::done(int result)
{
    tools_.picker = nullptr;
    core_.setSelection({});
    QDialog::done(result);
}

std::optional<std::string> DeletionPanel::pending() const
{
    if (current_ < 0 || current_ >= int(dependents_.size()))
        return std::nullopt;
    const Dependent &d = dependents_[std::size_t(current_)];
    if (d.remove)
        return std::nullopt;
    for (const std::string &u : d.uses)
        if (!d.replace.count(u))
            return u;
    return std::nullopt;
}

void DeletionPanel::choose(int row)
{
    if (row < 0 || row >= int(dependents_.size()))
        return;
    current_ = row;
    error_->clear();
    // The dependent shown, selected, in the view.
    core_.setSelection({dependents_[std::size_t(row)].id});
    tools_.showSelection();
    refresh();
}

void DeletionPanel::take(const ToolController::Pick &k)
{
    std::optional<std::string> old = pending();
    if (!old)
        return;
    const Shape *was = core_.shape(*old);
    Shape::Kind kind = kindOf(was);
    json input;
    if (kind == Shape::Kind::Point) {
        // Any point input: a point, a vertex, or a place.
        input = k.point;
        if (input.is_string() && input.get<std::string>() == *old)
            input = nullptr;
    } else if (const Shape *s = core_.shape(k.feature);
               s && kindOf(s) == kind && s->id != *old) {
        input = Core::refOf(s->id);
    }
    if (input.is_null()) {
        error_->setText(kind == Shape::Kind::Point
                            ? tr("Click a point, or a place")
                        : kind == Shape::Kind::Line
                            ? tr("Click a line")
                            : tr("Click a circle or an arc"));
        return;
    }
    error_->clear();
    Dependent &d = dependents_[std::size_t(current_)];
    d.replace[*old] = input;
    // On to the next dependent still to resolve.
    if (d.resolved())
        for (std::size_t i = 0; i < dependents_.size(); ++i)
            if (!dependents_[i].resolved()) {
                choose(int(i));
                return;
            }
    refresh();
}

// One row per dependent, whatever number of deleted inputs it uses.
bool DeletionPanel::addConflicts(const json &conflicts)
{
    bool added = false;
    for (const json &c : conflicts) {
        std::string id = c.value("id", "");
        std::string uses = c.value("dependsOn", "");
        auto it = std::find_if(dependents_.begin(), dependents_.end(),
                               [&](const Dependent &d) { return d.id == id; });
        if (it == dependents_.end()) {
            QString name = QString::fromStdString(c.value("name", ""));
            if (name.isEmpty())
                name = tr("anonymous %1").arg(
                    QString::fromStdString(c.value("type", "")));
            dependents_.push_back({id, name, {}, {}});
            it = dependents_.end() - 1;
            added = true;
        }
        if (std::find(it->uses.begin(), it->uses.end(), uses) ==
            it->uses.end()) {
            it->uses.push_back(uses);
            added = true;
        }
    }
    return added;
}

void DeletionPanel::deleteCurrent()
{
    if (current_ < 0 || current_ >= int(dependents_.size()))
        return;
    dependents_[std::size_t(current_)].remove = true;
    for (std::size_t i = 0; i < dependents_.size(); ++i)
        if (!dependents_[i].resolved()) {
            choose(int(i));
            return;
        }
    refresh();
}

void DeletionPanel::refresh()
{
    list_->blockSignals(true);
    list_->clear();
    for (const Dependent &d : dependents_) {
        QString state = d.remove       ? tr("deleted too")
                        : d.resolved() ? tr("new inputs")
                                       : tr("to resolve");
        auto *item = new QListWidgetItem(d.name + "  —  " + state);
        const Shape *s = core_.shape(d.id);
        item->setIcon(dpIcon(s ? s->type : QString(),
                             s ? iconStyleOf(s->role) : IconStyle::Geometry));
        if (!d.resolved()) {
            QFont f = item->font();
            f.setBold(true);
            item->setFont(f);
        }
        list_->addItem(item);
    }
    list_->setCurrentRow(current_);
    list_->blockSignals(false);
    bool all = std::all_of(dependents_.begin(), dependents_.end(),
                           [](const Dependent &d) { return d.resolved(); });
    // @impl 0f87-6b1a-4b77-c275
    // Not until every dependent is resolved.
    ok_->setEnabled(all);
    if (std::optional<std::string> old = pending()) {
        const Dependent &d = dependents_[std::size_t(current_)];
        const Shape *was = core_.shape(*old);
        Shape::Kind kind = kindOf(was);
        QString instead = kind == Shape::Kind::Point  ? tr("a point")
                          : kind == Shape::Kind::Line ? tr("a line")
                                                      : tr("a circle");
        what_->setText(tr("%1 uses %2, which is deleted: click %3 to use "
                          "instead.")
                           .arg(d.name, nameOf(was), instead));
        remove_->setEnabled(true);
    } else {
        what_->setText(all ? tr("Every dependent is resolved.")
                           : tr("Choose a dependent to resolve."));
        remove_->setEnabled(false);
    }
}

void DeletionPanel::run(json params)
{
    QString failure;
    auto c = connect(&core_, &Core::failed, this,
                     [&failure](const QString &m) { failure = m; });
    std::optional<json> r = core_.run(command_, params);
    disconnect(c);
    if (!r && core_.lastErrorCode() == "has-dependents" &&
        addConflicts(core_.lastErrorData())) {
        // What is deleted too has dependents of its own: they join the
        // list, to be resolved in turn.
        error_->clear();
        for (std::size_t i = 0; i < dependents_.size(); ++i)
            if (!dependents_[i].resolved()) {
                choose(int(i));
                return;
            }
        refresh();
        return;
    }
    if (!r) {
        // The core changed nothing: the panel stays, to try again.
        error_->setText(tr("The deletion failed: %1").arg(failure));
        return;
    }
    emit deleted();
    accept();
}

void DeletionPanel::confirm()
{
    json resolve = json::object();
    for (const Dependent &d : dependents_) {
        if (d.remove) {
            resolve[d.id] = {{"delete", true}};
            continue;
        }
        json replace = json::object();
        for (const auto &[old, input] : d.replace)
            replace[old] = input;
        resolve[d.id] = {{"replace", replace}};
    }
    json p = params_;
    p["resolve"] = resolve;
    run(p);
}

void DeletionPanel::cascade()
{
    json p = params_;
    p["cascade"] = true;
    run(p);
}
