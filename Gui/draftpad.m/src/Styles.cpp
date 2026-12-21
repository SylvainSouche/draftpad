#include "Styles.h"

#include "Core.h"
#include "Palette.h"
#include "Settings.h"
#include "Viewer.h"

#include <QColorDialog>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QGridLayout>
#include <QLabel>
#include <QPainter>
#include <QPalette>
#include <QPixmap>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QTabWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace {

/// The kinds of entity, as saved and as called in the dialog.
struct EntityName {
    const char *key, *label;
};
const std::array<EntityName, kEntities> kNames = {{
    {"point", QT_TRANSLATE_NOOP("Styles", "Points")},
    {"line", QT_TRANSLATE_NOOP("Styles", "Lines")},
    {"circle", QT_TRANSLATE_NOOP("Styles", "Circles")},
    {"arc", QT_TRANSLATE_NOOP("Styles", "Arcs")},
    {"wall", QT_TRANSLATE_NOOP("Styles", "Walls")},
    {"door", QT_TRANSLATE_NOOP("Styles", "Doors")},
    {"window", QT_TRANSLATE_NOOP("Styles", "Windows")},
    {"construction", QT_TRANSLATE_NOOP("Styles", "Construction geometry")},
    {"guide", QT_TRANSLATE_NOOP("Styles", "Guides")},
    {"annotation", QT_TRANSLATE_NOOP("Styles", "Annotations")},
    {"constraint", QT_TRANSLATE_NOOP("Styles", "Constraints")},
    {"constraintFull",
     QT_TRANSLATE_NOOP("Styles", "Constraints, fully constrained")},
    {"constraintOver",
     QT_TRANSLATE_NOOP("Styles", "Constraints, over-constrained")},
}};

QString tr(const char *text)
{
    return QCoreApplication::translate("Styles", text);
}

const char *mediumKey(Medium m)
{
    return m == Medium::Screen ? "screen" : "print";
}

} // namespace

// @impl 0f87-6b22-5a9a-6a83
Styles::Styles()
{
    auto set = [](std::array<EntityStyle, kEntities> &in, Entity e,
                  const QColor &color, const char *line, double width,
                  double size = 0) {
        in[std::size_t(e)] = {color, line, width, "cross", size, {}, 0, {}};
    };
    for (Entity e : {Entity::Line, Entity::Circle, Entity::Arc}) {
        set(screen, e, palette::geometry, "solid", 1.5);
        set(print, e, Qt::black, "solid", 0.53);
    }
    set(screen, Entity::Point, palette::geometry, "solid", 1.5, 8);
    set(print, Entity::Point, Qt::black, "solid", 0.53, 2.82);
    // @impl 0f87-6b22-88ef-7110
    set(screen, Entity::Wall, palette::geometry, "solid", 1.5);
    set(print, Entity::Wall, Qt::black, "solid", 0.53);
    screen[std::size_t(Entity::Wall)].fill = QColor(0xd3, 0xd7, 0xde);
    print[std::size_t(Entity::Wall)].fill = QColor(0xd9, 0xd9, 0xd9);
    // @impl 0f87-6b23-d30e-854b
    for (Entity e : {Entity::Door, Entity::Window}) {
        set(screen, e, palette::geometry, "solid", 1);
        set(print, e, Qt::black, "solid", 0.35);
    }
    set(screen, Entity::Construction, palette::construction, "dash", 1.5);
    set(print, Entity::Construction, QColor(Qt::gray), "dash", 0.53);
    set(screen, Entity::Guide, palette::guide, "dash", 1);
    set(print, Entity::Guide, palette::guide, "dash", 0.35);
    set(screen, Entity::Annotation, palette::annotation, "solid", 1.2);
    set(screen, Entity::Constraint, palette::constraint, "solid", 1.2);
    set(screen, Entity::ConstraintFull, palette::full, "solid", 1.2);
    set(screen, Entity::ConstraintOver, palette::over, "solid", 1.2);
    for (Entity e : {Entity::Annotation, Entity::Constraint,
                     Entity::ConstraintFull, Entity::ConstraintOver})
        set(print, e, Qt::black, "solid", 0.42);
}

Styles &Styles::current()
{
    static Styles s;
    return s;
}

StyleFields fieldsOf(Medium m, Entity e)
{
    StyleFields f;
    switch (e) {
    case Entity::Point:
        f.line = f.point = f.text = true;
        break;
    case Entity::Line:
    case Entity::Circle:
    case Entity::Arc:
    case Entity::Door:
    case Entity::Window:
    case Entity::Construction:
        f.line = f.pattern = true;
        break;
    case Entity::Wall:
        f.line = f.pattern = f.fill = true;
        break;
    case Entity::Guide:
        f.line = f.pattern = true;
        f.shown = m == Medium::Screen;
        break;
    case Entity::Annotation:
    case Entity::Constraint:
        f.line = f.pattern = f.text = true;
        break;
    case Entity::ConstraintFull:
    case Entity::ConstraintOver:
        f.shown = m == Medium::Screen;
        break;
    }
    return f;
}

Entity entityOf(const Shape &s)
{
    if (s.kind == Shape::Kind::Guide)
        return Entity::Guide;
    // @impl 0f87-6b22-88ef-7110
    if (s.isOpening() && s.prop("kind") != "opening")
        return s.prop("kind") == "door" ? Entity::Door : Entity::Window;
    if (s.isWall() || s.isOpening() || s.face)
        return Entity::Wall;
    if (s.construction || s.axis)
        return Entity::Construction;
    switch (s.kind) {
    case Shape::Kind::Point:
        return Entity::Point;
    case Shape::Kind::Circle:
        return Entity::Circle;
    case Shape::Kind::Arc:
        return Entity::Arc;
    default:
        return Entity::Line;
    }
}

namespace {

/// The limits of a width or a size, as typed and as read.
struct Range {
    double least, most, step;
    int decimals;
};
Range widthRange(Medium m)
{
    return m == Medium::Screen ? Range{0.5, 20, 0.5, 1}
                               : Range{0.05, 5, 0.05, 2};
}
Range sizeRange(Medium m)
{
    return m == Medium::Screen ? Range{2, 100, 1, 0}
                               : Range{0.5, 50, 0.25, 2};
}
Range textRange(Medium m)
{
    return m == Medium::Screen ? Range{6, 72, 1, 0} : Range{1, 25, 0.25, 2};
}

bool offered(const graphics::Choices &choices, const QString &value)
{
    return value != "svg" && !value.isEmpty() &&
           std::any_of(choices.begin(), choices.end(),
                       [&](const auto &c) { return value == c.first; });
}

} // namespace

void Styles::load()
{
    QSettings q;
    *this = Styles();
    for (Medium m : {Medium::Screen, Medium::Print})
        for (std::size_t i = 0; i < kEntities; ++i) {
            EntityStyle &s = of(m)[i];
            const StyleFields f = fieldsOf(m, Entity(i));
            const QString at =
                QString("styles/%1/%2/").arg(mediumKey(m), kNames[i].key);
            // What was not saved, or makes no sense, stays built in.
            auto number = [&](const char *key, double &v, const Range &r) {
                bool ok = false;
                const double saved = q.value(at + key).toDouble(&ok);
                if (ok && std::isfinite(saved) && saved > 0)
                    v = std::clamp(saved, r.least, r.most);
            };
            const QColor c(q.value(at + "color").toString());
            if (c.isValid())
                s.color = c;
            const QColor fill(q.value(at + "fill").toString());
            if (f.fill && fill.isValid())
                s.fill = fill;
            const QString line = q.value(at + "line").toString();
            if (offered(graphics::lineChoices(), line))
                s.line = line;
            const QString point = q.value(at + "point").toString();
            if (offered(graphics::pointChoices(), point))
                s.point = point;
            number("width", s.width, widthRange(m));
            if (f.point)
                number("size", s.size, sizeRange(m));
            if (f.text) {
                // One that is not installed stays: Qt draws another.
                s.font = q.value(at + "font").toString();
                number("text", s.text, textRange(m));
            }
        }
}

void Styles::save() const
{
    QSettings q;
    const Styles d;
    q.remove("styles");
    for (Medium m : {Medium::Screen, Medium::Print})
        for (std::size_t i = 0; i < kEntities; ++i) {
            const EntityStyle &s = of(m, Entity(i)), &was = d.of(m, Entity(i));
            const QString at =
                QString("styles/%1/%2/").arg(mediumKey(m), kNames[i].key);
            if (s.color != was.color)
                q.setValue(at + "color", s.color.name());
            if (s.fill != was.fill)
                q.setValue(at + "fill", s.fill.name());
            if (s.line != was.line)
                q.setValue(at + "line", s.line);
            if (s.width != was.width)
                q.setValue(at + "width", s.width);
            if (s.point != was.point)
                q.setValue(at + "point", s.point);
            if (s.size != was.size)
                q.setValue(at + "size", s.size);
            if (s.font != was.font)
                q.setValue(at + "font", s.font);
            if (s.text != was.text)
                q.setValue(at + "text", s.text);
        }
}

namespace graphics {

// @impl 0f87-6b1c-26e7-7408
const Choices &lineChoices()
{
    static const Choices v = {
        {"", QT_TRANSLATE_NOOP("MainWindow", "default")},
        {"solid", QT_TRANSLATE_NOOP("MainWindow", "solid")},
        {"dash", QT_TRANSLATE_NOOP("MainWindow", "dash")},
        {"dot", QT_TRANSLATE_NOOP("MainWindow", "dot")},
        {"dash-dot", QT_TRANSLATE_NOOP("MainWindow", "dash-dot")},
        {"dash-dot-dot", QT_TRANSLATE_NOOP("MainWindow", "dash-dot-dot")}};
    return v;
}

const Choices &pointChoices()
{
    static const Choices v = {
        {"", QT_TRANSLATE_NOOP("MainWindow", "default")},
        {"cross", QT_TRANSLATE_NOOP("MainWindow", "cross")},
        {"plus", QT_TRANSLATE_NOOP("MainWindow", "plus")},
        {"dot", QT_TRANSLATE_NOOP("MainWindow", "small dot")},
        {"big-dot", QT_TRANSLATE_NOOP("MainWindow", "big dot")},
        {"circle", QT_TRANSLATE_NOOP("MainWindow", "circle")},
        {"square", QT_TRANSLATE_NOOP("MainWindow", "square")},
        {"svg", QT_TRANSLATE_NOOP("MainWindow", "symbol...")}};
    return v;
}

QIcon choiceIcon(bool point, const QString &value)
{
    const qreal ratio = 2;
    QPixmap pix(QSize(point ? 16 : 36, 16) * ratio);
    pix.setDevicePixelRatio(ratio);
    pix.fill(Qt::transparent);
    QPainter p(&pix);
    p.setRenderHint(QPainter::Antialiasing);
    const QColor ink = QPalette().color(QPalette::Text);
    if (point) {
        graphics::drawPoint(p, {8, 8}, value, 10, ink, 1.5);
    } else {
        p.setPen(QPen(ink, 1.5, graphics::penStyle(value)));
        p.drawLine(QPointF(2, 8), QPointF(34, 8));
    }
    return QIcon(pix);
}

// @impl 0f87-6b22-5a9a-6a83
QFont textFont(const EntityStyle &s, const QFont &base)
{
    QFont f = base;
    if (!s.font.isEmpty())
        f.setFamily(s.font);
    if (s.text > 0)
        f.setPixelSize(std::max(1, int(std::lround(s.text))));
    return f;
}

} // namespace graphics

// --- the dialog -----------------------------------------------------------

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

} // namespace

// @impl 0f87-6b22-5a9a-6a83
bool editStyles(QWidget *parent, const std::function<void()> &changed)
{
    const Styles before = Styles::current();
    QDialog dialog(parent);
    dialog.setObjectName("styles");
    dialog.setWindowTitle(tr("Styles"));
    auto *tabs = new QTabWidget;
    tabs->setObjectName("media");
    // What shows each row's style again in its fields.
    std::vector<std::function<void()>> shows[2];
    auto apply = [&dialog, &changed] {
        for (QWidget *w : dialog.findChildren<QWidget *>("sample"))
            w->update();
        if (changed)
            changed();
    };
    QStringList families;
    for (const QString &family : QFontDatabase::families())
        if (!QFontDatabase::isPrivateFamily(family))
            families << family;
    for (Medium m : {Medium::Screen, Medium::Print}) {
        const bool screen = m == Medium::Screen;
        const QString unit = screen ? tr(" px") : tr(" mm");
        auto *page = new QWidget;
        auto *grid = new QGridLayout(page);
        const QStringList heads = {QString(),     tr("Color"), tr("Line"),
                                   tr("Width"),   tr("Fill"),
                                   tr("Symbol"),  tr("Size"),
                                   tr("Font"),    tr("Text size"),
                                   tr("Example")};
        for (int c = 0; c < heads.size(); ++c)
            grid->addWidget(new QLabel("<b>" + heads[c] + "</b>"), 0, c);
        int r = 0;
        for (std::size_t i = 0; i < kEntities; ++i) {
            const Entity e = Entity(i);
            const StyleFields f = fieldsOf(m, e);
            if (!f.shown)
                continue;
            ++r;
            EntityStyle *s = &Styles::current().of(m)[i];
            const QString name =
                QString("%1.%2.").arg(mediumKey(m), kNames[i].key);
            auto &show = shows[screen ? 0 : 1];
            grid->addWidget(new QLabel(tr(kNames[i].label)), r, 0);

            auto color = [&](const char *key, QColor *value, int column) {
                auto *button = new QPushButton;
                button->setObjectName(name + key);
                button->setAutoDefault(false);
                auto showColor = [button, value] {
                    QPixmap pix(40, 14);
                    pix.fill(*value);
                    button->setIcon(QIcon(pix));
                    button->setIconSize(pix.size());
                    button->setToolTip(value->name());
                };
                QObject::connect(
                    button, &QPushButton::clicked, &dialog,
                    [value, &dialog, showColor, apply, i] {
                        const QColor c = QColorDialog::getColor(
                            *value, &dialog, tr(kNames[i].label));
                        if (!c.isValid())
                            return;
                        *value = c;
                        showColor();
                        apply();
                    });
                showColor();
                show.push_back(showColor);
                grid->addWidget(button, r, column);
            };
            color("color", &s->color, 1);
            if (f.fill)
                color("fill", &s->fill, 4);

            auto list = [&](const char *key, bool point, QString *value,
                            int column) {
                auto *box = new QComboBox;
                box->setObjectName(name + key);
                for (const auto &[v, label] : point
                                                  ? graphics::pointChoices()
                                                  : graphics::lineChoices())
                    if (offered(point ? graphics::pointChoices()
                                      : graphics::lineChoices(),
                                v))
                        box->addItem(graphics::choiceIcon(point, v),
                                     QCoreApplication::translate(
                                         "MainWindow", label),
                                     QString(v));
                auto showList = [box, value] {
                    const QSignalBlocker block(box);
                    box->setCurrentIndex(box->findData(*value));
                };
                showList();
                show.push_back(showList);
                QObject::connect(box, &QComboBox::currentIndexChanged,
                                 &dialog, [box, value, apply] {
                                     *value = box->currentData().toString();
                                     apply();
                                 });
                grid->addWidget(box, r, column);
            };
            auto number = [&](const char *key, double *value,
                              const Range &range, bool optional,
                              int column) {
                auto *box = new QDoubleSpinBox;
                box->setObjectName(name + key);
                box->setDecimals(range.decimals);
                box->setSingleStep(range.step);
                // One step under the least is none: the default.
                const double none = range.least - range.step;
                box->setRange(optional ? none : range.least, range.most);
                box->setSuffix(unit);
                if (optional)
                    box->setSpecialValueText(tr("default"));
                auto showNumber = [box, value, optional, none] {
                    const QSignalBlocker block(box);
                    box->setValue(optional && *value <= 0 ? none : *value);
                };
                showNumber();
                show.push_back(showNumber);
                QObject::connect(
                    box, &QDoubleSpinBox::valueChanged, &dialog,
                    [box, value, optional, apply](double v) {
                        *value = optional && v <= box->minimum() ? 0 : v;
                        apply();
                    });
                grid->addWidget(box, r, column);
                return box;
            };
            if (f.pattern)
                list("line", false, &s->line, 2);
            if (f.line)
                number("width", &s->width, widthRange(m), false, 3);
            if (f.point)
                list("point", true, &s->point, 5);
            if (f.point)
                number("size", &s->size, sizeRange(m), false, 6)
                    ->setToolTip(tr("The size of the symbol"));
            if (f.text) {
                auto *box = new QComboBox;
                box->setObjectName(name + "font");
                box->setToolTip(f.point ? tr("The font of the points' names")
                                        : tr("The font of the text"));
                box->addItem(tr("default"), QString());
                for (const QString &family : families)
                    box->addItem(family, family);
                // Not as wide as the longest name.
                box->setSizeAdjustPolicy(
                    QComboBox::AdjustToMinimumContentsLengthWithIcon);
                box->setMinimumContentsLength(14);
                auto showFont = [box, s] {
                    const QSignalBlocker block(box);
                    if (box->findData(s->font) < 0) // not installed
                        box->addItem(s->font, s->font);
                    box->setCurrentIndex(box->findData(s->font));
                };
                showFont();
                show.push_back(showFont);
                QObject::connect(box, &QComboBox::currentIndexChanged,
                                 &dialog, [box, s, apply] {
                                     s->font = box->currentData().toString();
                                     apply();
                                 });
                grid->addWidget(box, r, 7);
                number("text", &s->text, textRange(m), true, 8)
                    ->setToolTip(f.point
                                     ? tr("The height of the points' names")
                                     : tr("The height of the text"));
            }
            auto *sample = new Sample(m, e);
            sample->setObjectName("sample");
            grid->addWidget(sample, r, 9);
        }
        grid->setRowStretch(r + 1, 1);
        grid->setColumnStretch(0, 1);
        tabs->addTab(page, screen ? tr("Screen") : tr("Print"));
    }
    auto *note = new QLabel(
        tr("These are the defaults: a feature's own graphics, set in the "
           "parameter editor, win over them. Print is also for PDF."));
    note->setWordWrap(true);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok |
                                         QDialogButtonBox::Cancel |
                                         QDialogButtonBox::RestoreDefaults);
    auto *restore = buttons->button(QDialogButtonBox::RestoreDefaults);
    restore->setToolTip(tr("The built-in look, for the tab shown"));
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog,
                     &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog,
                     &QDialog::reject);
    QObject::connect(restore, &QPushButton::clicked, &dialog, [&] {
        const int tab = tabs->currentIndex();
        const Medium m = tab == 0 ? Medium::Screen : Medium::Print;
        Styles d;
        Styles::current().of(m) = d.of(m);
        for (auto &show : shows[tab])
            show();
        apply();
    });
    auto *layout = new QVBoxLayout(&dialog);
    layout->addWidget(tabs, 1);
    layout->addWidget(note);
    layout->addWidget(buttons);
    if (dialog.exec() != QDialog::Accepted) {
        Styles::current() = before;
        if (changed)
            changed();
        return false;
    }
    Styles::current().save();
    return true;
}
