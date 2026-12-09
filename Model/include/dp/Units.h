/// @file Units.h
/// Units of values: a drawing has a length unit, and a value given to a
/// command may carry its own unit, converted to the drawing's.
#pragma once

#include <dp/Export.h>

#include <string>
#include <string_view>

namespace dp {

/// What a numeric value measures, which decides how a unit is read.
enum class ValueKind {
    Length, ///< In the drawing's length unit.
    Angle,  ///< In degrees.
    Scalar  ///< Without unit, such as a parameter along a curve.
};

/// The default length unit of a new drawing (metric, SI).
// @impl 0f87-6b19-659a-0807
inline constexpr const char *kDefaultUnit = "mm";

/// True when the name is a known length unit (um, mm, cm, dm, m, km,
/// in, ft, yd, pt).
DP_API bool isLengthUnit(std::string_view unit);

/// The size of one unit, in millimetres.
/// @throws dp::Error "unknown-unit"
DP_API double unitInMm(std::string_view unit);

/// Reads a value written as a number optionally followed by a unit,
/// such as "12.5", "12.5 cm", "1in" or "30 deg", and returns it in the
/// drawing unit for a length, in degrees for an angle.
/// @throws dp::Error "bad-value" or "unknown-unit"
DP_API double parseValue(std::string_view text, ValueKind kind,
                         std::string_view drawingUnit);

} // namespace dp
