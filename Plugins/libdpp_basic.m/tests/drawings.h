// Drawings generated for the tests of the solver: plans of joined walls
// with openings, and loose sketches.
#pragma once

#include <dp/Document.h>
#include <dp/Evaluator.h>
#include <dp/Plugin.h>
#include <dp/Registry.h>
#include <dp/Session.h>

#include <stdexcept>
#include <string>
#include <vector>

extern "C" const DpPluginInfo *dpPluginEntry(void);

namespace drawings {

using namespace dp;
using nlohmann::json;

/// The same numbers each time, on every platform.
class Dice {
public:
    explicit Dice(unsigned seed) : s_(seed * 7919u + 17u) {}
    int below(int n)
    {
        s_ = s_ * 1103515245u + 12345u;
        return int((s_ >> 16) % 32768u) % n;
    }
    double between(double a, double b)
    {
        return a + (b - a) * below(10001) / 10000.0;
    }
    bool chance(int percent) { return below(100) < percent; }

private:
    unsigned s_;
};

inline void load(Registry &registry)
{
    registerCoreCommands(registry);
    if (!PluginLoader::registerPlugin(*dpPluginEntry(), registry).loaded)
        throw std::runtime_error("the basic plugin does not load");
}

inline Id add(Document &doc, const char *type, std::vector<Id> on,
              json props = json::object(), std::vector<double> params = {})
{
    Feature f;
    f.type = type;
    f.anonymous = true;
    for (Id id : on)
        f.refs.push_back({id, {}});
    f.props = std::move(props);
    f.params = std::move(params);
    return doc.add(f);
}

inline Id point(Document &doc, double x, double y)
{
    return add(doc, "point", {}, json::object(), {x, y});
}

/// A dimension that drives, with the value it measures now, and more.
inline Id driving(Document &doc, const char *type, std::vector<Id> on,
                  double more = 0)
{
    Feature f;
    f.type = type;
    for (Id id : on)
        f.refs.push_back({id, {}});
    const double value =
        doc.typeOf(f).measure(f, Evaluator(doc)).value_or(0);
    return add(doc, type, on,
               {{"constraint", true}, {"value", value + more}});
}

/// A plan on the active tab: rooms in rows and columns, each stretch of
/// wall horizontal or vertical but those that would be redundant, every
/// row and column dimensioned from the last, a door or window in every
/// stretch, held at a distance from the corner.
struct Plan {
    std::vector<Id> points, lines, walls, openings, dimensions;

    Plan(Document &doc, int across, int down, bool withWalls = true,
         double room = 4000)
    {
        auto at = [&](int i, int j) { return points[j * (across + 1) + i]; };
        for (int j = 0; j <= down; ++j)
            for (int i = 0; i <= across; ++i)
                points.push_back(point(doc, i * room, j * room));
        add(doc, "fixed", {points[0]}, {{"x", 0}, {"y", 0}});
        for (int j = 0; j <= down; ++j)
            for (int i = 0; i < across; ++i) {
                lines.push_back(
                    add(doc, "line", {at(i, j), at(i + 1, j)}));
                add(doc, "horizontal", {lines.back()});
                if (j == 0)
                    dimensions.push_back(
                        driving(doc, "length", {lines.back()}));
            }
        for (int i = 0; i <= across; ++i)
            for (int j = 0; j < down; ++j) {
                lines.push_back(
                    add(doc, "line", {at(i, j), at(i, j + 1)}));
                add(doc, "vertical", {lines.back()});
                if (i == 0)
                    dimensions.push_back(
                        driving(doc, "length", {lines.back()}));
            }
        if (!withWalls)
            return;
        for (Id line : lines) {
            const Id wall = add(doc, "wall", {line},
                                {{"width", 200}, {"side", "center"}});
            walls.push_back(wall);
            for (const char *side : {"left", "right"})
                add(doc, "face", {wall}, {{"side", side}});
            const Id opening =
                add(doc, "opening", {wall},
                    {{"width", 900},
                     {"kind", "door"},
                     {"from", "start"},
                     {"hinge", "start"},
                     {"swing", "left"}},
                    {1000});
            openings.push_back(opening);
            const Id jamb = add(doc, "jamb", {opening}, {{"side", "start"}});
            add(doc, "jamb", {opening}, {{"side", "end"}});
            for (const char *side : {"left", "right"})
                add(doc, "face", {opening}, {{"side", side}});
            dimensions.push_back(
                add(doc, "distance", {doc.get(line).refs[0].id, jamb},
                    {{"constraint", true}, {"value", 1000}}));
        }
    }
};

} // namespace drawings
