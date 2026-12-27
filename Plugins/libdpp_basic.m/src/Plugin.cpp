// The entry point of the basic plugin.
#include "Basic.h"

#include <dp/Plugin.h>

#include <cmath>
#include <numbers>

namespace dp::basic {

void badFeature(const Feature &f, const std::string &why)
{
    throw Error("bad-feature", "a " + f.type + " " + why);
}

void expectRefs(const Feature &f, std::size_t min, std::size_t max)
{
    if (f.refs.size() < min || f.refs.size() > max) {
        std::string n = min == max ? std::to_string(min)
                                   : std::to_string(min) + " to " +
                                         std::to_string(max);
        badFeature(f, "takes " + n + " references");
    }
}

std::size_t firstInput(const Feature &f)
{
    return f.props.value("operation", nlohmann::json()) == true ? 1 : 0;
}

std::vector<Ref> inputs(const Feature &f)
{
    std::size_t k = std::min(firstInput(f), f.refs.size());
    return {f.refs.begin() + static_cast<std::ptrdiff_t>(k), f.refs.end()};
}

Vec2 direction(const Line &l)
{
    Vec2 d = l.q - l.p;
    double n = d.norm();
    if (n < 1e-12)
        throw Error("degenerate", "a line of zero length has no "
                                  "direction");
    return d * (1 / n);
}

double signedDistance(Vec2 p, const Line &l)
{
    return direction(l).cross(p - l.p);
}

double wrapAngle(double rad)
{
    constexpr double pi = std::numbers::pi;
    rad = std::fmod(rad + pi, 2 * pi);
    if (rad <= 0)
        rad += 2 * pi;
    return rad - pi;
}

namespace {

void registerAll(Registry *registry)
{
    registerGeometry(*registry);
    registerWalls(*registry);
    registerConstraints(*registry);
    registerOperations(*registry);
    registerTools(*registry); // last: they name the types above
}

} // namespace

} // namespace dp::basic

// @impl 0f87-6b19-659b-c8b0
DP_PLUGIN("basic", "0.1.0", dp::basic::registerAll)
