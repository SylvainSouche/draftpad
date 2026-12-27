// The active tool: what it takes from the selection and from clicks, and
// what it asks for.
#include "ToolController.h"

#include "Graphics.h"
#include "Plane.h"

#include <algorithm>
#include <map>

using json = nlohmann::json;

using plane::distance;

namespace {

constexpr std::pair<Tool, const char *> kNames[] = {
    {Tool::Select, "select"},     {Tool::Point, "point"},
    {Tool::Line, "line"},         {Tool::Circle, "circle"},
    {Tool::Arc, "arc"},           {Tool::Polyline, "polyline"},
    {Tool::Split, "split"},       {Tool::Cut, "cut"},
    {Tool::Relimit, "relimit"},   {Tool::Symmetry, "symmetry"},
    {Tool::Wall, "wall"},         {Tool::Opening, "opening"},
    {Tool::Door, "door"},         {Tool::Window, "window"},
};

/// Whether an operation can cut a shape.
bool cuttable(const Shape &s)
{
    return s.kind == Shape::Kind::Line || s.kind == Shape::Kind::Circle ||
           s.kind == Shape::Kind::Arc;
}

} // namespace

const char *toolName(Tool tool)
{
    for (const auto &[t, name] : kNames)
        if (t == tool)
            return name;
    return "tool";
}

std::optional<Tool> toolNamed(const std::string &key)
{
    for (const auto &[t, name] : kNames)
        if (key == name)
            return t;
    return std::nullopt;
}

ToolController::ToolController(Core &core, ViewPort &port, QObject *parent)
    : QObject(parent), core_(core), port_(port)
{
    under_ = core_.under({0, 0}, 0);
    // What is under the mouse is no longer what it was.
    auto again = [this] {
        look(now_.mouse);
        emit changed();
    };
    connect(&core_, &Core::changed, this, again);
    connect(&port_, &ViewPort::changed, this, again);
    connect(&core_, &Core::selectionChanged, this, &ToolController::changed);
}

void ToolController::setTool(Tool tool, bool persistent)
{
    now_.tool = tool;
    persistent_ = tool != Tool::Select && persistent;
    forget();
    restoreCursor();
    if (tool != Tool::Select)
        consumeSelection();
    updatePrompt();
    emit changed();
    emit toolChanged();
}

void ToolController::setPluginTool(const json &tool, bool persistent)
{
    plugin_ = tool;
    setTool(Tool::Plugin, persistent);
}

QString ToolController::toolKey() const
{
    if (now_.tool == Tool::Plugin)
        return "tool:" + QString::fromStdString(plugin_.value("name", ""));
    return toolName(now_.tool);
}

void ToolController::forget()
{
    now_.inputs.clear();
    now_.preview.reset();
    now_.picked.clear();
    now_.placing = false;
    now_.pickPreview.reset();
    now_.poly.clear();
    now_.polyArcNext = false;
    now_.polyDirection.reset();
    now_.target.clear();
    now_.cutter.clear();
    now_.cuts.clear();
    now_.opIds.clear();
    opIdsDone_ = false;
}

void ToolController::finish()
{
    if (!persistent_) {
        setTool(Tool::Select);
        return;
    }
    forget();
    updatePrompt();
    emit changed();
}

void ToolController::restoreCursor()
{
    emit cursorChanged(now_.tool == Tool::Select ? Qt::ArrowCursor
                                                 : Qt::CrossCursor);
}

void ToolController::showAll()
{
    std::vector<const Shape *> all;
    for (const Shape &s : core_.shapes())
        if (s.active && core_.onActiveTab(s) && core_.shown(s))
            all.push_back(&s);
    if (const std::optional<QRectF> box = shapesExtent(all))
        port_.fit(*box);
    else
        port_.reset();
}

void ToolController::showSelection()
{
    std::vector<const Shape *> chosen;
    for (const std::string &id : core_.selection())
        if (const Shape *s = core_.shape(id); s && s->active)
            chosen.push_back(s);
    if (const std::optional<QRectF> box = shapesExtent(chosen))
        port_.fit(*box);
}

// --- what a tool takes from the selection ----------------------------

// @impl 0f87-6b19-b088-ecd0
void ToolController::consumeSelection()
{
    switch (now_.tool) {
    case Tool::Plugin:
        consumeForPlugin();
        return;
    // @impl 0f87-6b19-fc44-7cc4
    // Symmetry copies what is selected; split, cut and relimit take a
    // selected line, circle or arc.
    case Tool::Symmetry:
        for (const std::string &id : core_.selectedFeatures())
            if (!Core::isFrame(id))
                now_.opIds.push_back(id);
        opIdsDone_ = !now_.opIds.empty();
        if (opIdsDone_)
            core_.setSelection({});
        return;
    // @impl 0f87-6b22-88ef-7110
    // Wall takes every line selected, at once.
    case Tool::Wall:
        if (const auto ids = selectedForWalls(); !ids.empty()) {
            makeWalls(ids);
            finish();
        }
        return;
    case Tool::Split:
    case Tool::Cut:
    case Tool::Relimit:
        if (core_.selection().size() == 1)
            if (const Shape *s = core_.shape(core_.selection().front());
                s && core_.onActiveTab(*s) && cuttable(*s)) {
                now_.target = s->id;
                core_.setSelection({});
            }
        return;
    case Tool::Line:
    case Tool::Circle:
    case Tool::Arc:
        consumePoints();
        return;
    default:
        return;
    }
}

void ToolController::consumeForPlugin()
{
    // The selected features, as far as the tool's forms take them.
    const std::vector<std::string> chosen = core_.selection();
    for (const std::string &id : chosen) {
        const Shape *s = core_.shape(id);
        if (!s || now_.placing)
            break;
        const std::vector<std::string> next = nextKinds();
        const std::vector<std::string> kinds = s->inputKinds();
        const auto k = std::find_first_of(kinds.begin(), kinds.end(),
                                          next.begin(), next.end());
        if (k == kinds.end())
            break;
        now_.picked.push_back({*k, Core::refOf(id), s->a, id});
        if (!exactForm())
            continue;
        if (plugin_.value("leader", false) || plugin_.value("text", false))
            now_.placing = true;
        else
            makePlugin(std::nullopt);
    }
    if (!now_.picked.empty())
        core_.setSelection({});
}

void ToolController::consumePoints()
{
    // The selected points are the tool's first inputs, in the order they
    // were selected; the selection is then used up.
    std::vector<ToolInput> points;
    for (const std::string &id : core_.selection())
        if (const Shape *s = core_.shape(id);
            s && s->kind == Shape::Kind::Point)
            points.push_back({s->a, Core::refOf(id), Candidate::Kind::Point});
    if (points.empty())
        return;
    core_.setSelection({});
    const std::size_t want = now_.tool == Tool::Circle ? 1 : 2;
    if (points.size() > want)
        points.resize(want);
    now_.inputs = points;
    if (now_.tool == Tool::Line && now_.inputs.size() == 2) {
        core_.run("feature.create",
                  {{"type", "line"},
                   {"refs", {now_.inputs[0].value, now_.inputs[1].value}}});
        finish();
    }
}

// --- what a tool asks for --------------------------------------------

void ToolController::updatePrompt()
{
    QString what = promptText();
    if (!what.isEmpty() && persistent_)
        what += tr(" (Escape ends)");
    emit prompt(what);
}

QString ToolController::promptText() const
{
    const bool first = now_.inputs.empty(), whole = now_.target.empty();
    switch (now_.tool) {
    case Tool::Select:
        return QString();
    case Tool::Point:
        return tr("Point: click where it goes");
    case Tool::Line:
        return first ? tr("Line: click its first point")
                     : tr("Line: click its second point");
    case Tool::Circle:
        return first ? tr("Circle: click its center")
                     : tr("Circle: click a point on it");
    case Tool::Arc:
        return first                     ? tr("Arc: click its center")
               : now_.inputs.size() == 1 ? tr("Arc: click where it starts")
                                         : tr("Arc: click where it ends, "
                                              "counterclockwise");
    case Tool::Polyline:
        return first ? tr("Polyline: click its first point; drag for an arc")
                     : tr("Polyline: click the next point, drag for an "
                          "arc; double click the last one, or right click "
                          "or Enter to end; the first point closes");
    case Tool::Split:
        return whole ? tr("Split: click a line, circle or arc")
                     : tr("Split: click where to cut it; a double click or "
                          "Enter ends");
    case Tool::Cut:
        return whole ? tr("Cut: click a line, circle or arc")
                     : tr("Cut: click what cuts it, a line, circle or "
                          "point");
    case Tool::Relimit:
        return whole                 ? tr("Relimit: click a line, circle or "
                                          "arc")
               : now_.cutter.empty() ? tr("Relimit: click what cuts it")
                                     : tr("Relimit: click the part to keep");
    case Tool::Symmetry:
        return !opIdsDone_ ? tr("Symmetry: click what to copy; a double "
                                "click or Enter goes on")
               : keepSymmetric_
                   ? tr("Symmetry: click the axis or center; the copy "
                        "stays symmetric")
                   : tr("Symmetry: click the axis or center");
    case Tool::Wall:
        return tr("Wall: click a line");
    // @impl 0f87-6b23-d30e-854b
    case Tool::Opening:
        return tr("Opening: click a wall");
    case Tool::Door:
        return tr("Door: click a wall, on the side it opens to; shift "
                  "hinges it at its other side");
    case Tool::Window:
        return tr("Window: click a wall");
    case Tool::Plugin:
        return pluginPrompt();
    }
    return QString();
}

QString ToolController::pluginPrompt() const
{
    const QString label = QString::fromStdString(plugin_.value("label", ""));
    const bool text = plugin_.value("text", false);
    if (now_.placing)
        return label + ": " +
               (text ? tr("click where the text goes")
                     : tr("click where it goes"));
    static const std::map<std::string, QString> names = {
        {"point", tr("a point")},
        {"line", tr("a line")},
        {"circle", tr("a circle")},
        {"curve", tr("a curve")},
        {"feature", tr("a feature")}};
    QStringList kinds;
    for (const std::string &k : nextKinds())
        kinds << names.at(k);
    if (text && now_.picked.empty())
        kinds << tr("where the text goes");
    return label + ": " + tr("click ") + kinds.join(tr(" or "));
}

// --- clicks ----------------------------------------------------------

void ToolController::click(QPointF s, Qt::KeyboardModifiers mods)
{
    shift_ = mods & Qt::ShiftModifier;
    if (picker) {
        picker({inputAt(s, shift_).value, featureAt(s)});
        return;
    }
    switch (now_.tool) {
    case Tool::Select:
        select(s, mods & (Qt::ShiftModifier | Qt::ControlModifier));
        return;
    case Tool::Point:
        clickPoint(inputAt(s, shift_));
        return;
    case Tool::Line:
        clickLine(inputAt(s, shift_));
        return;
    case Tool::Circle:
        clickCircle(inputAt(s, shift_));
        return;
    case Tool::Arc:
        clickArc(inputAt(s, shift_));
        return;
    case Tool::Polyline:
        clickPolyline(inputAt(s, shift_), false, {});
        return;
    case Tool::Plugin:
        clickPlugin(s);
        return;
    default:
        clickOperation(s);
        return;
    }
}

// What the core refuses, it tells with its failed().

void ToolController::clickPoint(const ToolInput &in)
{
    // A named point where the candidate is, anchored as it says.
    if (in.kind == Candidate::Kind::Point) {
        emit prompt(tr("A point is already there"));
        return;
    }
    core_.run("feature.create", {{"type", "point"},
                                 {"params", {in.at.x(), in.at.y()}},
                                 {"anchors", in.anchors}});
    finish();
}

void ToolController::clickLine(const ToolInput &in)
{
    if (now_.inputs.empty()) {
        now_.inputs.push_back(in);
        updatePrompt();
        return;
    }
    if (distance(port_.toScreen(now_.inputs[0].at),
                 port_.toScreen(in.at)) < 1) {
        emit prompt(tr("The two points of a line are apart"));
        return;
    }
    core_.run("feature.create",
              {{"type", "line"},
               {"refs", {now_.inputs[0].value, in.value}}});
    finish();
}

void ToolController::clickCircle(const ToolInput &in)
{
    if (now_.inputs.empty()) {
        now_.inputs.push_back(in);
        updatePrompt();
        return;
    }
    const double r = distance(now_.inputs[0].at, in.at);
    if (r * port_.scale() < 1) {
        emit prompt(tr("A circle has a radius"));
        return;
    }
    core_.run("feature.create", {{"type", "circle"},
                                 {"refs", {now_.inputs[0].value}},
                                 {"params", {r}}});
    finish();
}
