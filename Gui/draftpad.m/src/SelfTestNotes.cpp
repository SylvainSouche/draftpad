// The self test: every kind of constraint and annotation is drawn, and
// can be clicked where it is.
#include "NotePainter.h"
#include "Plane.h"
#include "SelfTest.h"

#include <QImage>
#include <QMenu>
#include <QPainter>

#include <algorithm>

using json = nlohmann::json;
using testinput::mouse;

namespace {

/// A kind of note: how to make it, and by what name to report it.
struct NoteCase {
    const char *name;
    json feature;
};

std::vector<NoteCase> noteCases()
{
    const json off = {{"constraint", false}};
    auto placed = [](double x, double y, json props) {
        props["leader"] = {x, y};
        return props;
    };
    auto note = [](const char *type, json refs, json props) {
        return json{{"type", type},
                    {"refs", std::move(refs)},
                    {"props", std::move(props)}};
    };
    const json none = json::object();
    const json diameter = {{"constraint", false}, {"measure", "diameter"}};
    return {
        {"coincident", note("coincident", {"P", "A"}, none)},
        {"horizontal", note("horizontal", {"A"}, none)},
        {"horizontal points", note("horizontal", {"P", "Q"}, none)},
        {"vertical", note("vertical", {"B"}, none)},
        {"parallel", note("parallel", {"A", "C"}, none)},
        {"orthogonal", note("orthogonal", {"A", "B"}, none)},
        {"collinear", note("collinear", {"A", "E"}, none)},
        {"tangent", note("tangent", {"T", "K"}, none)},
        {"symmetric", note("symmetric", {"M", "N", "B"}, none)},
        {"curve parameter", note("curveParameter", {"P", "A"}, none)},
        {"fixed", note("fixed", {"Q"}, {{"constraint", true}})},
        {"coordinates", note("fixed", {"Q"}, placed(90, 50, off))},
        {"distance", note("distance", {"P", "Q"}, off)},
        {"distance to a line", note("distance", {"Q", "C"}, off)},
        {"dx", note("dx", {"P", "Q"}, off)},
        {"dx placed", note("dx", {"P", "Q"}, placed(50, 70, off))},
        {"dy", note("dy", {"P", "Q"}, off)},
        {"length", note("length", {"A"}, off)},
        {"radius", note("length", {"K"}, off)},
        {"radius placed", note("length", {"K"}, placed(260, 80, off))},
        {"diameter", note("length", {"K"}, diameter)},
        {"angle", note("angle", {"A", "D"}, off)},
        {"text", note("text", json::array(),
                      {{"text", "Hall"}, {"position", {10, 60}}})},
        {"text on a line", note("text", {"A"}, {{"text", "Edge"},
                                                {"position", {40, 60}}})},
    };
}

} // namespace

void SelfTest::everyNote()
{
    core.run("document.new", {{"unit", "mm"}});
    const std::vector<std::pair<const char *, json>> drawn = {
        {"A", {{0, 0}, {100, 0}}},    {"B", {{50, -40}, {50, 40}}},
        {"C", {{0, 80}, {100, 80}}},  {"D", {{0, 0}, {80, 60}}},
        {"E", {{120, 0}, {150, 0}}},  {"T", {{150, 20}, {250, 20}}}};
    for (const auto &[name, refs] : drawn)
        core.run("feature.create",
                 {{"type", "line"}, {"name", name}, {"refs", refs}});
    core.run("feature.create", {{"type", "circle"},
                                {"name", "K"},
                                {"refs", {{200, 50}}},
                                {"params", {30}}});
    const std::vector<std::pair<const char *, json>> points = {
        {"P", {20, 0}}, {"Q", {60, 40}}, {"M", {30, 20}}, {"N", {70, 20}}};
    for (const auto &[name, at] : points)
        core.run("feature.create",
                 {{"type", "point"}, {"name", name}, {"params", at}});
    tools.showAll();
    for (const NoteCase &c : noteCases()) {
        const auto made = core.run("feature.create", c.feature);
        const Shape *s = made ? core.shape((*made)["id"]) : nullptr;
        QImage blank(v.size(), QImage::Format_ARGB32);
        blank.fill(Qt::white);
        QImage image = blank;
        bool found = false;
        if (s) {
            QPainter p(&image);
            NotePainter painter(p, core, port,
                                Styles::current().of(Medium::Screen,
                                                     Entity::Annotation),
                                Qt::white);
            painter.draw(*s);
            const auto &hits = painter.hits();
            found = std::any_of(hits.begin(), hits.end(),
                                [&](const NoteHit &h) {
                                    return h.second == s->id &&
                                           h.first.isValid();
                                });
        }
        check(qPrintable(QString("a note is drawn: %1").arg(c.name)),
              found && image != blank,
              made ? QString() : QString("not made"));
        if (made)
            core.run("feature.delete", {{"ids", {(*made)["id"]}}});
    }
}

// A script may give a note properties that make no sense: the window
// draws what it can of it, and lives on.
void SelfTest::oddNotes()
{
    const std::vector<json> odd = {nullptr, "x", 5, true, {1}, {1, "y"},
                                   {{"x", 1}}};
    const std::vector<std::string> keys = {
        "leader", "position", "measure", "infinite",
        "orientation", "constraint", "text", "kind"};
    int made = 0;
    for (const NoteCase &c : noteCases())
        for (const std::string &key : keys)
            for (const json &value : odd) {
                json f = c.feature;
                f["props"][key] = value;
                const auto r = core.run("feature.create", f);
                if (!r)
                    continue; // refused: as well
                ++made;
                core.setSelection({(*r)["id"]});
                v.grab();
                v.drawingExtent(true);
                mouse(&v, QEvent::MouseMove, port.toScreen({50, 0}),
                      Qt::NoButton, Qt::NoButton);
                delete window.contextMenu((*r)["id"]);
                core.run("edit.undo");
            }
    check("odd properties of notes do no harm", made > 0);
    core.run("document.new");
    core.setSelection({});
    const auto text = core.run("feature.create",
                               {{"type", "text"},
                                {"props", {{"text", "A text to hold"}}}});
    v.grab(); // what a click finds is where it was drawn
    const QPointF held = port.toScreen({0, 0}) + QPointF(25, 0);
    drag(held, held + port.toScreen({15, 25}) - port.toScreen({0, 0}));
    const Shape *s = text ? core.shape((*text)["id"]) : nullptr;
    const auto at = s ? s->placeProp("position") : std::nullopt;
    check("a text given no place is at the origin, and moves from there",
          at && plane::distance(*at, {15, 25}) < 1);
}
