// The commands on what is added to features: custom attributes, graphics.
#include "CoreCommands.h"
#include "Describe.h"

#include <dp/CommandArgs.h>
#include <dp/Document.h>
#include <dp/Error.h>
#include <dp/Registry.h>
#include <dp/Schema.h>
#include <dp/Session.h>

#include <algorithm>

namespace dp {

namespace arg = schema;

namespace {

/// attribute.set
json setAttribute(Session &s, const json &p)
{
    Document &doc = s.document();
    Feature f = doc.get(featureArg(doc, required(p, "id")));
    const std::string name = required(p, "name");
    if (name.empty())
        throw Error("bad-params", "an attribute has a name");
    auto it = std::find_if(
        f.attributes.begin(), f.attributes.end(),
        [&](const Attribute &a) { return a.name == name; });
    if (it == f.attributes.end()) {
        if (!p.contains("type"))
            throw Error("bad-params", "a new attribute needs a "
                                      "type");
        std::string type = p["type"];
        f.attributes.push_back(
            {name, type,
             attributeValue(p.value("value", json()), type,
                            doc.unit())});
    } else {
        std::string type = p.value("type", it->type);
        it->value = attributeValue(p.value("value", it->value),
                                   type, doc.unit());
        it->type = type;
    }
    doc.replace(f);
    return describe(s, doc.get(f.id));
}

/// attribute.rename
json renameAttribute(Session &s, const json &p)
{
    Document &doc = s.document();
    Feature f = doc.get(featureArg(doc, required(p, "id")));
    const std::string name = required(p, "name"),
                      to = required(p, "to");
    if (!f.attribute(name))
        throw Error("unknown-attribute",
                    f.name + " has no attribute " + name);
    if (to.empty())
        throw Error("bad-params", "an attribute has a name");
    if (to != name && f.attribute(to))
        throw Error("name-taken",
                    f.name + " already has an attribute " + to);
    for (Attribute &a : f.attributes)
        if (a.name == name)
            a.name = to;
    doc.replace(f);
    return describe(s, doc.get(f.id));
}

/// attribute.delete
json deleteAttribute(Session &s, const json &p)
{
    Document &doc = s.document();
    Feature f = doc.get(featureArg(doc, required(p, "id")));
    const std::string name = required(p, "name");
    if (!f.attribute(name))
        throw Error("unknown-attribute",
                    f.name + " has no attribute " + name);
    std::erase_if(f.attributes, [&](const Attribute &a) {
        return a.name == name;
    });
    doc.replace(f);
    return describe(s, doc.get(f.id));
}

// @impl 0f87-6b1c-26e7-7408
/// feature.style
json styleFeatures(Session &s, const json &p)
{
    Document &doc = s.document();
    const json &style = required(p, "style");
    std::vector<Feature> changed;
    for (Id id : idsArg(doc, p)) {
        Feature f = doc.get(id);
        f.style = styleArg(s, f, f.style, style);
        changed.push_back(std::move(f));
    }
    // All checked first: one bad feature changes none.
    json ids = json::array();
    for (Feature &f : changed) {
        ids.push_back(idToString(f.id));
        doc.replace(std::move(f));
    }
    s.solveLater(); // nothing moved
    return json{{"styled", ids}};
}

} // namespace

// @impl 0f87-6b1c-26e7-0de1
void addAttributeCommands(Registry &r)
{
    r.addCommand(
        "attribute.set",
        "Adds a custom attribute to a feature, or changes one: its type "
        "(integer, real, length, angle, boolean or text; needed to add one) "
        "and its value, a JSON value or a text as typed (\"12\", \"1.5 in\", "
        "\"30 deg\", \"yes\"). A type changed alone converts the value",
        arg::object({{"id", arg::feature()},
                     {"name", arg::text("The attribute")},
                     {"type", arg::oneOf(
                         {"integer", "real", "length", "angle", "boolean",
                          "text"},
                         "Its type")},
                     {"value", arg::any("Its value, or a text as typed")}},
                    {"id", "name"}),
        Access::Edits, setAttribute);
    r.addCommand(
        "attribute.rename", "Renames a custom attribute of a feature",
        arg::object({{"id", arg::feature()},
                     {"name", arg::text("The attribute")},
                     {"to", arg::text("Its new name")}}, {"id", "name", "to"}),
        Access::Edits, renameAttribute);
    r.addCommand(
        "attribute.delete", "Deletes a custom attribute of a feature",
        arg::object({{"id", arg::feature()},
                     {"name", arg::text("The attribute")}}, {"id", "name"}),
        Access::Edits, deleteAttribute);
    r.addCommand(
        "feature.style",
        "Sets the graphics of geometry and guides: color (\"#rrggbb\"), line "
        "(solid, dash, dot, dash-dot, dash-dot-dot), width (screen pixels), "
        "point (cross, plus, dot, big-dot, circle, square) and size (screen "
        "pixels); a null resets one to the default",
        arg::object({{"ids", arg::features()},
                     {"style", arg::mapping(
                         "The settings to change: color, line, width, point, "
                         "size, marker (a symbol, with point svg), annotation "
                         "({symbol, offset, unit, size, leader})")}},
                    {"ids", "style"}),
        Access::Edits, styleFeatures);
}

} // namespace dp
