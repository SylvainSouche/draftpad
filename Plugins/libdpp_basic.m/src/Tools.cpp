// The basic plugin's tools: how a GUI makes its constraints and
// annotations from clicks, one toolbar button each.
#include <Basic.h>

#include <dp/Registry.h>

#include <string>
#include <vector>

namespace dp::basic {

namespace {

using json = nlohmann::json;

// Typed parameters, not json: a braced list of one element passed as
// json is an array with some compilers and the element itself with
// others (FreeBSD's clang 19).
using Inputs = std::vector<std::string>;

json form(Inputs inputs, const char *type, json props = json::object())
{
    return {{"inputs", json(std::move(inputs))}, {"type", type},
            {"props", std::move(props)}};
}

json tool(const char *name, const char *label, const char *group,
          const char *description, std::vector<json> forms,
          bool leader = false)
{
    return {{"name", name},         {"label", label},
            {"group", group},       {"description", description},
            {"forms", json(std::move(forms))}, {"leader", leader},
            {"text", false}};
}

const Inputs pp = {"point", "point"};

/// The constraint toolbar.
void registerConstraintTools(Registry &r)
{
    const json on = {{"constraint", true}};
    r.addTool(tool("coincident", "Coincidence", "constraint",
                   "Two points at one place, or a point on a curve",
                   {form(pp, "coincident"),
                    form({"point", "curve"}, "coincident"),
                    form({"curve", "point"}, "coincident")}));
    r.addTool(tool("parallel", "Parallel", "constraint",
                   "Two lines parallel",
                   {form({"line", "line"}, "parallel")}));
    r.addTool(tool("orthogonal", "Orthogonal", "constraint",
                   "Two lines orthogonal",
                   {form({"line", "line"}, "orthogonal")}));
    // @impl 0f87-6b20-1a37-2adf
    r.addTool(tool("collinear", "Collinear", "constraint",
                   "Two lines on one line",
                   {form({"line", "line"}, "collinear")}));
    r.addTool(tool("horizontal", "Horizontal", "constraint",
                   "A line, or two points, horizontal",
                   {form({"line"}, "horizontal"), form(pp, "horizontal")}));
    r.addTool(tool("vertical", "Vertical", "constraint",
                   "A line, or two points, vertical",
                   {form({"line"}, "vertical"), form(pp, "vertical")}));
    r.addTool(tool("tangent", "Tangent", "constraint",
                   "A line and a circle, or two circles, tangent",
                   {form({"line", "circle"}, "tangent"),
                    form({"circle", "line"}, "tangent"),
                    form({"circle", "circle"}, "tangent")}));
    r.addTool(tool("angle", "Angle", "constraint",
                   "The angle from a first line to a second; a last "
                   "click places it",
                   {form({"line", "line"}, "angle", on)}, true));
    r.addTool(tool("distance", "Distance", "constraint",
                   "The distance between two points, a point and a line, "
                   "or two lines, kept parallel (0 if they cross); a last "
                   "click places it",
                   {form(pp, "distance", on),
                    form({"point", "line"}, "distance", on),
                    form({"line", "point"}, "distance", on),
                    form({"line", "line"}, "distance", on)},
                   true));
    r.addTool(tool("dx", "Horizontal Distance", "constraint",
                   "The horizontal distance from a first point to a second",
                   {form(pp, "dx", on)}, true));
    r.addTool(tool("dy", "Vertical Distance", "constraint",
                   "The vertical distance from a first point to a second",
                   {form(pp, "dy", on)}, true));
    r.addTool(tool("length", "Length", "constraint",
                   "The length of a segment, or the radius of a circle or "
                   "arc; a last click places it",
                   {form({"line"}, "length", on),
                    form({"circle"}, "length", on)},
                   true));
    r.addTool(tool("curveParameter", "Point on Curve At", "constraint",
                   "A point kept where it is along a line or arc, or at "
                   "its angle on a circle",
                   {form({"point", "curve"}, "curveParameter")}));
    r.addTool(tool("fixed", "Fixed", "constraint",
                   "A point fixed where it is, or a feature's position and "
                   "orientation",
                   {form({"point"}, "fixed", on), form({"line"}, "fixed", on),
                    form({"circle"}, "fixed", on)}));
    r.addTool(tool("symmetric", "Symmetric", "constraint",
                   "Two points symmetric about a line, or about a point",
                   {form({"point", "point", "line"}, "symmetric"),
                    form({"point", "point", "point"}, "symmetric")}));
}

/// The annotation toolbar: the same types, not constraining.
void registerAnnotationTools(Registry &r)
{
    const json off = {{"constraint", false}};
    r.addTool(tool("xy", "X-Y", "annotation",
                   "Shows the coordinates of a point; a last click places "
                   "them",
                   {form({"point"}, "fixed", off)}, true));
    r.addTool(tool("lengthNote", "Length", "annotation",
                   "Shows the length of a segment, or the distance between "
                   "two points or a point and a line; a last click places "
                   "it",
                   {form({"line"}, "length", off),
                    form({"circle"}, "length", off),
                    form(pp, "distance", off),
                    form({"point", "line"}, "distance", off)},
                   true));
    // @impl 0f87-6b21-165f-64bc
    r.addTool(tool("distanceNote", "Distance", "annotation",
                   "Shows the distance between two points, a point and a "
                   "line, or two lines (0 if they cross); a last click "
                   "places it",
                   {form(pp, "distance", off),
                    form({"point", "line"}, "distance", off),
                    form({"line", "point"}, "distance", off),
                    form({"line", "line"}, "distance", off)},
                   true));
    r.addTool(tool("angleNote", "Angle", "annotation",
                   "Shows the angle from a first line to a second; a last "
                   "click places it",
                   {form({"line", "line"}, "angle", off)}, true));
    json text = tool("text", "Text", "annotation",
                     "A text, free where clicked, or with a leader to the "
                     "feature clicked first",
                     {form(Inputs{}, "text"),
                      form({"feature"}, "text")});
    text["text"] = true;
    r.addTool(text);
}

} // namespace

// @impl 0f87-6b19-b5f8-5f0e
void registerTools(Registry &r)
{
    registerConstraintTools(r);
    registerAnnotationTools(r);
}

} // namespace dp::basic
