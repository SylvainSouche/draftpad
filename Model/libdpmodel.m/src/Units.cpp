// Lengths and angles with a unit, read and converted.
#include <dp/Error.h>
#include <dp/Units.h>

#include <cctype>
#include <charconv>
#include <locale>
#include <sstream>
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

/// Reads the number at the start of s, in the C locale whatever the
/// process's is (Qt sets the user's); end is where it stops. Returns
/// false when s does not start with one.
bool readNumber(std::string_view s, double &value, std::size_t &end)
{
#if defined(__cpp_lib_to_chars) && __cpp_lib_to_chars >= 201611L
    auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), value);
    end = static_cast<std::size_t>(p - s.data());
    return ec == std::errc();
#else
    // No floating-point from_chars (libc++ before 20): find the
    // number's extent, then read only that, so no letter of the unit
    // reaches the stream.
    auto digits = [&](std::size_t &i) {
        std::size_t from = i;
        while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i])))
            ++i;
        return i - from;
    };
    std::size_t i = 0;
    if (i < s.size() && s[i] == '-')
        ++i;
    std::size_t n = digits(i);
    if (i < s.size() && s[i] == '.') {
        ++i;
        n += digits(i);
    }
    if (n == 0)
        return false;
    if (i < s.size() && (s[i] == 'e' || s[i] == 'E')) {
        std::size_t j = i + 1;
        if (j < s.size() && (s[j] == '+' || s[j] == '-'))
            ++j;
        if (digits(j) > 0)
            i = j;
    }
    std::istringstream in{std::string(s.substr(0, i))};
    in.imbue(std::locale::classic());
    in >> value;
    end = i;
    return !in.fail();
#endif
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
    std::size_t end = 0;
    if (!readNumber(s, value, end))
        throw Error("bad-value",
                    "not a number: '" + std::string(text) + "'");
    std::string_view unit = trim(s.substr(end));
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
