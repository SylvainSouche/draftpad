/// @file CommandArgs.h
/// Reading command parameters: features, references and values.
#pragma once

#include <dp/Export.h>
#include <dp/Feature.h>
#include <dp/Units.h>

#include <nlohmann/json.hpp>

#include <set>
#include <string>
#include <vector>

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

/// A point input, made a point feature when it is not one yet. Besides
/// the forms of refArg:
/// - [x, y]: a new anonymous point there (a click on empty space);
/// - {"on": <curve>, "at": [x, y]}: a new anonymous point anchored to
///   the curve, at the nearest place to (x, y);
/// - {"intersect": [<curve>, <curve>], "at": [x, y]} or
///   "intersect(A,B)": the anonymous point anchored to both, shared if
///   it exists; "at" picks among crossings of curves other than lines.
/// A vertex that is an input of its feature is that input (the start of
/// a line is its first point); any other vertex, such as the center of
/// a circle, gives the anonymous point anchored to it, shared if it
/// exists. A reference to a whole feature is kept as is.
/// @throws dp::Error "bad-ref", "unknown-feature" or "no-intersection"
DP_API Ref pointInput(Document &doc, const nlohmann::json &arg);

/// The inputs of a feature, as an array: each one as for pointInput.
DP_API std::vector<Ref> inputsArg(Document &doc,
                                  const nlohmann::json &arg);

/// A numeric parameter: a number, in the drawing unit or degrees, or a
/// string with a unit such as "2 in".
/// @throws dp::Error "bad-value" or "unknown-unit"
DP_API double valueArg(const nlohmann::json &arg, ValueKind kind,
                       const std::string &drawingUnit);

/// Deletes features, resolving the features that depend on them as
/// feature.delete describes: params "cascade" (delete them too) and
/// "resolve" ({id: {delete: true} | {refs: [...]} | {replace: {old:
/// new}}}). Unresolved dependents fail the whole deletion, which then
/// changes nothing.
/// @return {"deleted": [...], "reassigned": [...]}
/// @throws dp::Error "has-dependents", with the open dependents as data
DP_API nlohmann::json deleteFeatures(Document &doc, std::set<Id> ids,
                                     const nlohmann::json &params);

/// A tab, given by identifier or name.
/// @throws dp::Error "unknown-tab"
DP_API Id tabArg(const Document &doc, const nlohmann::json &arg);

/// A layer, given by identifier or name (a name is looked for in the
/// active tab first).
/// @throws dp::Error "unknown-layer"
DP_API Id layerArg(const Document &doc, const nlohmann::json &arg);

/// A required member of a parameters object.
/// @throws dp::Error "bad-params" when it is missing
DP_API const nlohmann::json &required(const nlohmann::json &params,
                                      const char *key);

} // namespace dp
