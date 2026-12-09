#include <dp/Error.h>
#include <dp/Units.h>

#include <cctype>
#include <charconv>
#include <string>

namespace dp {

namespace {

struct UnitDef {
    std::string_view name;
    double mm;
};

constexpr UnitDef kLengthUnits[] = {
    {"um", 0.001}, {"mm", 1},     {"cm", 10},     {"dm", 100},
    {"m", 1000},   {"km", 1e6},   {"in", 25.4},   {"ft", 304.8},
    {"yd", 914.4}, {"pt", 25.4 / 72},
};

const UnitDef *findLength(std::string_view unit)
{
    for (const UnitDef &u : kLengthUnits)
        if (u.name == unit)
            return &u;
    return nullptr;
}

std::string_view trim(std::string_view s)
{
    while (!s.empty() && std::isspace((unsigned char)s.front()))
        s.remove_prefix(1);
    while (!s.empty() && std::isspace((unsigned char)s.back()))
        s.remove_suffix(1);
    return s;
}

} // namespace

bool isLengthUnit(std::string_view unit)
{
    return findLength(unit) != nullptr;
}

double unitInMm(std::string_view unit)
{
    if (const UnitDef *u = findLength(unit))
        return u->mm;
    throw Error("unknown-unit",
                "unknown length unit '" + std::string(unit) + "'");
}

// @impl 0f87-6b19-659a-0807
double parseValue(std::string_view text, ValueKind kind,
                  std::string_view drawingUnit)
{
    std::string_view s = trim(text);
    double value = 0;
    auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(),
                                     value);
    if (ec != std::errc())
        throw Error("bad-value",
                    "not a number: '" + std::string(text) + "'");
    std::string_view unit = trim(
        s.substr(static_cast<std::size_t>(end - s.data())));
    if (unit.empty())
        return value;
    switch (kind) {
    case ValueKind::Length:
        return value * unitInMm(unit) / unitInMm(drawingUnit);
    case ValueKind::Angle:
        if (unit == "deg" || unit == "°")
            return value;
        if (unit == "rad")
            return value * 180 / 3.14159265358979323846;
        throw Error("unknown-unit",
                    "unknown angle unit '" + std::string(unit) + "'");
    case ValueKind::Scalar:
        break;
    }
    throw Error("bad-value",
                "this value takes no unit: '" + std::string(text) + "'");
}

} // namespace dp
