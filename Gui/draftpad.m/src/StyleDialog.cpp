// The Styles dialog: a tab for the screen and one for print, in each a
// row for a kind of entity, with the fields its style has.
#include "Graphics.h"
#include "Settings.h"
#include "StyleFields.h"

#include <QColorDialog>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QGridLayout>
#include <QLabel>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTabWidget>
#include <QVBoxLayout>

#include <functional>
#include <vector>

using namespace styling;

namespace {

/// How an entity looks: a line, a point's symbol and name, or a note's
/// text on its line, on the view's background or on paper.
class Sample : public QWidget {
public:
    Sample(Medium m, Entity e) : medium_(m), entity_(e)
    {
        setFixedSize(120, 26);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const bool paper = medium_ == Medium::Print;
        const QColor back =
            paper ? QColor(Qt::white) : ViewSettings::current().background;
        p.fillRect(rect(), back);
        const Styles &all = Styles::current();
        EntityStyle s = all.of(medium_, entity_);
        if (entity_ == Entity::ConstraintFull ||
            entity_ == Entity::ConstraintOver) {
            const QColor own = s.color;
            s = all.of(medium_, Entity::Constraint);
            s.color = own;
        }
        // Paper as large as life.
        const double k = paper ? logicalDpiX() / 25.4 : 1;
        s.text *= k;
        const QFont font = graphics::textFont(s, p.font());
        const QPointF c = QRectF(rect()).center();
        if (fieldsOf(medium_, entity_).point) {
            const QPointF at(width() / 4.0, c.y());
            graphics::drawPoint(p, at, s.point, s.size * k, s.color,
                                s.width * k);
            p.setPen(s.color);
            p.setFont(font);
            p.drawText(QRectF(width() / 2.0, 0, width() / 2.0, height()),
                       Qt::AlignLeft | Qt::AlignVCenter, "P1");
            return;
        }
        p.setPen(QPen(s.color, s.width * k, graphics::penStyle(s.line)));
        if (fieldsOf(medium_, entity_).fill) {
            p.fillRect(QRectF(8, 6, width() - 16, height() - 12), s.fill);
            for (double y : {6.0, height() - 6.0})
                p.drawLine(QPointF(8, y), QPointF(width() - 8, y));
            return;
        }
        p.drawLine(QPointF(8, c.y()), QPointF(width() - 8, c.y()));
        if (entity_ < Entity::Annotation)
            return;
        p.setFont(font);
        const QString text =
            entity_ == Entity::Annotation ? "12.5" : "H 40";
        QRectF box = QFontMetricsF(font).boundingRect(text);
        box.moveCenter(c);
        p.fillRect(box.adjusted(-3, 0, 3, 0), back);
        p.drawText(box, Qt::AlignCenter, text);
    }

private:
    Medium medium_;
    Entity entity_;
};

/// The families offered: those of the system that are not private.
QStringList fontFamilies()
{
    QStringList families;
    for (const QString &family : QFontDatabase::families())
        if (!QFontDatabase::isPrivateFamily(family))
            families << family;
    return families;
}

// @impl 0f87-6b22-5a9a-6a83
/// The dialog. Its fields change the styles in use, at once.
class StyleDialog : public QDialog {
public:
    StyleDialog(QWidget *parent, const std::function<void()> &changed);

private:
    /// The row being made: whose style, and where its fields go.
    struct Row {
        Medium medium;
        EntityStyle *style;
        QString name; ///< The start of its fields' object names.
        QString label;
        QGridLayout *grid;
        int at;
    };

    void addPage(Medium m);
    void addRow(const Row &row, Entity e);
    void addColor(const Row &row, const char *key, QColor *value,
                  int column);
    void addList(const Row &row, const char *key, bool point,
                 QString *value, int column);
    QWidget *addNumber(const Row &row, const char *key, double *value,
                       const Range &range, bool optional, int column);
    void addFont(const Row &row, const QString &tip);
    QDialogButtonBox *makeButtons();
    /// Shows a style in a field, now and when it is restored.
    void keepShown(const Row &row, std::function<void()> show);
    /// The built-in look, for the tab shown.
    void restore();
    /// A style changed: the examples and the view follow.
    void apply();

    std::function<void()> changed_;
    QTabWidget *tabs_ = new QTabWidget;
    QStringList families_ = fontFamilies();
    /// What shows each row's style again in its fields, by medium.
    std::vector<std::function<void()>> shows_[2];
};

StyleDialog::StyleDialog(QWidget *parent,
                         const std::function<void()> &changed)
    : QDialog(parent), changed_(changed)
{
    setObjectName("styles");
    setWindowTitle(styling::tr("Styles"));
    tabs_->setObjectName("media");
    addPage(Medium::Screen);
    addPage(Medium::Print);
    auto *note = new QLabel(styling::tr(
        "These are the defaults: a feature's own graphics, set in the "
        "parameter editor, win over them. Print is also for PDF."));
    note->setWordWrap(true);
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(tabs_, 1);
    layout->addWidget(note);
    layout->addWidget(makeButtons());
}

QDialogButtonBox *StyleDialog::makeButtons()
{
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok |
                                         QDialogButtonBox::Cancel |
                                         QDialogButtonBox::RestoreDefaults);
    auto *defaults = buttons->button(QDialogButtonBox::RestoreDefaults);
    defaults->setToolTip(
        styling::tr("The built-in look, for the tab shown"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(defaults, &QPushButton::clicked, this, [this] { restore(); });
    return buttons;
}

void StyleDialog::apply()
{
    for (QWidget *w : findChildren<QWidget *>("sample"))
        w->update();
    if (changed_)
        changed_();
}

void StyleDialog::restore()
{
    const Medium m =
        tabs_->currentIndex() == 0 ? Medium::Screen : Medium::Print;
    Styles d;
    Styles::current().of(m) = d.of(m);
    for (auto &show : shows_[std::size_t(m)])
        show();
    apply();
}

void StyleDialog::keepShown(const Row &row, std::function<void()> show)
{
    show();
    shows_[std::size_t(row.medium)].push_back(std::move(show));
}

void StyleDialog::addPage(Medium m)
{
    auto *page = new QWidget;
    auto *grid = new QGridLayout(page);
    const char *heads[] = {"",
                           QT_TRANSLATE_NOOP("Styles", "Color"),
                           QT_TRANSLATE_NOOP("Styles", "Line"),
                           QT_TRANSLATE_NOOP("Styles", "Width"),
                           QT_TRANSLATE_NOOP("Styles", "Fill"),
                           QT_TRANSLATE_NOOP("Styles", "Symbol"),
                           QT_TRANSLATE_NOOP("Styles", "Size"),
                           QT_TRANSLATE_NOOP("Styles", "Font"),
                           QT_TRANSLATE_NOOP("Styles", "Text size"),
                           QT_TRANSLATE_NOOP("Styles", "Example")};
    int column = 0;
    for (const char *head : heads) {
        if (*head)
            grid->addWidget(new QLabel("<b>" + styling::tr(head) + "</b>"),
                            0, column);
        ++column;
    }
    int r = 0;
    for (std::size_t i = 0; i < kEntities; ++i) {
        if (!fieldsOf(m, Entity(i)).shown)
            continue;
        addRow({m, &Styles::current().of(m)[i],
                QString("%1.%2.").arg(mediumKey(m), kNames[i].key),
                styling::tr(kNames[i].label), grid, ++r},
               Entity(i));
    }
    grid->setRowStretch(r + 1, 1);
    grid->setColumnStretch(0, 1);
    tabs_->addTab(page, m == Medium::Screen ? styling::tr("Screen")
                                            : styling::tr("Print"));
}

void StyleDialog::addRow(const Row &row, Entity e)
{
    const Medium m = row.medium;
    const StyleFields f = fieldsOf(m, e);
    EntityStyle *s = row.style;
    row.grid->addWidget(new QLabel(row.label), row.at, 0);
    addColor(row, "color", &s->color, 1);
    if (f.fill)
        addColor(row, "fill", &s->fill, 4);
    if (f.pattern)
        addList(row, "line", false, &s->line, 2);
    if (f.line)
        addNumber(row, "width", &s->width, widthRange(m), false, 3);
    if (f.point) {
        addList(row, "point", true, &s->point, 5);
        addNumber(row, "size", &s->size, sizeRange(m), false, 6)
            ->setToolTip(styling::tr("The size of the symbol"));
    }
    if (f.text) {
        addFont(row, f.point ? styling::tr("The font of the points' names")
                             : styling::tr("The font of the text"));
        addNumber(row, "text", &s->text, textRange(m), true, 8)
            ->setToolTip(f.point
                             ? styling::tr("The height of the points' names")
                             : styling::tr("The height of the text"));
    }
    auto *sample = new Sample(m, e);
    sample->setObjectName("sample");
    row.grid->addWidget(sample, row.at, 9);
}

void StyleDialog::addColor(const Row &row, const char *key, QColor *value,
                           int column)
{
    auto *button = new QPushButton;
    button->setObjectName(row.name + key);
    button->setAutoDefault(false);
    auto show = [button, value] {
        QPixmap pix(40, 14);
        pix.fill(*value);
        button->setIcon(QIcon(pix));
        button->setIconSize(pix.size());
        button->setToolTip(value->name());
    };
    keepShown(row, show);
    connect(button, &QPushButton::clicked, this,
            [this, value, show, label = row.label] {
                const QColor c = QColorDialog::getColor(*value, this, label);
                if (!c.isValid())
                    return;
                *value = c;
                show();
                apply();
            });
    row.grid->addWidget(button, row.at, column);
}

void StyleDialog::addList(const Row &row, const char *key, bool point,
                          QString *value, int column)
{
    auto *box = new QComboBox;
    box->setObjectName(row.name + key);
    const graphics::Choices &choices =
        point ? graphics::pointChoices() : graphics::lineChoices();
    for (const auto &[v, label] : choices)
        if (offered(choices, v))
            box->addItem(graphics::choiceIcon(point, v),
                         QCoreApplication::translate("MainWindow", label),
                         QString(v));
    keepShown(row, [box, value] {
        const QSignalBlocker block(box);
        box->setCurrentIndex(box->findData(*value));
    });
    connect(box, &QComboBox::currentIndexChanged, this,
            [this, box, value] {
                *value = box->currentData().toString();
                apply();
            });
    row.grid->addWidget(box, row.at, column);
}

QWidget *StyleDialog::addNumber(const Row &row, const char *key,
                                double *value, const Range &range,
                                bool optional, int column)
{
    auto *box = new QDoubleSpinBox;
    box->setObjectName(row.name + key);
    box->setDecimals(range.decimals);
    box->setSingleStep(range.step);
    // One step under the least is none: the default.
    const double none = range.least - range.step;
    box->setRange(optional ? none : range.least, range.most);
    box->setSuffix(row.medium == Medium::Screen ? styling::tr(" px")
                                                : styling::tr(" mm"));
    if (optional)
        box->setSpecialValueText(styling::tr("default"));
    keepShown(row, [box, value, optional, none] {
        const QSignalBlocker block(box);
        box->setValue(optional && *value <= 0 ? none : *value);
    });
    connect(box, &QDoubleSpinBox::valueChanged, this,
            [this, box, value, optional](double v) {
                *value = optional && v <= box->minimum() ? 0 : v;
                apply();
            });
    row.grid->addWidget(box, row.at, column);
    return box;
}

void StyleDialog::addFont(const Row &row, const QString &tip)
{
    auto *box = new QComboBox;
    box->setObjectName(row.name + "font");
    box->setToolTip(tip);
    box->addItem(styling::tr("default"), QString());
    for (const QString &family : families_)
        box->addItem(family, family);
    // Not as wide as the longest name.
    box->setSizeAdjustPolicy(
        QComboBox::AdjustToMinimumContentsLengthWithIcon);
    box->setMinimumContentsLength(14);
    EntityStyle *s = row.style;
    keepShown(row, [box, s] {
        const QSignalBlocker block(box);
        if (box->findData(s->font) < 0) // not installed
            box->addItem(s->font, s->font);
        box->setCurrentIndex(box->findData(s->font));
    });
    connect(box, &QComboBox::currentIndexChanged, this, [this, box, s] {
        s->font = box->currentData().toString();
        apply();
    });
    row.grid->addWidget(box, row.at, 7);
}

} // namespace

// @impl 0f87-6b22-5a9a-6a83
bool editStyles(QWidget *parent, const std::function<void()> &changed)
{
    const Styles before = Styles::current();
    StyleDialog dialog(parent, changed);
    if (dialog.exec() != QDialog::Accepted) {
        Styles::current() = before;
        if (changed)
            changed();
        return false;
    }
    Styles::current().save();
    return true;
}
