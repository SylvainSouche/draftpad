/// @file CommandArgs.h
/// Reading command parameters: features, references and values.
#pragma once

#include <dp/Export.h>
#include <dp/Feature.h>
#include <dp/Units.h>

#include <nlohmann/json.hpp>

#include <string>

namespace dp {

class Document;

/// The feature a parameter designates: its identifier as a string, or
/// its name.
/// @throws dp::Error "unknown-feature"
DP_API Id featureArg(const Document &doc, const nlohmann::json &arg);

/// The reference a parameter designates. Accepted forms:
/// - a feature, as for featureArg: "Line1";
/// - a vertex by call: "center(Circle1)", "start(Line1)";
/// - {"feature": <feature>, "vertex": "end"};
/// - {"frame": "origin" | "x-axis" | "y-axis"}.
/// @throws dp::Error "bad-ref" or "unknown-feature"
DP_API Ref refArg(const Document &doc, const nlohmann::json &arg);

/// A numeric parameter: a number, in the drawing unit or degrees, or a
/// string with a unit such as "2 in".
/// @throws dp::Error "bad-value" or "unknown-unit"
DP_API double valueArg(const nlohmann::json &arg, ValueKind kind,
                       const std::string &drawingUnit);

/// A required member of a parameters object.
/// @throws dp::Error "bad-params" when it is missing
DP_API const nlohmann::json &required(const nlohmann::json &params,
                                      const char *key);

} // namespace dp
