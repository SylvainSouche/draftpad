/// @file Feature.h
/// The data of a feature, the one kind of entity of a drawing.
#pragma once

#include <dp/Export.h>
#include <dp/Id.h>

#include <nlohmann/json.hpp>

#include <string>
#include <vector>

namespace dp {

/// What a feature is to the application.
enum class Role {
    Geometry,   ///< Drawing geometry: points, lines, circles, arcs.
    Constraint, ///< An equation the solver keeps satisfied.
    Annotation, ///< Shown, measured, never constraining.
    Guide       ///< A non-primitive helper dragged from a ruler.
};

/// The name of a role, as used in JSON.
DP_API const char *roleName(Role role);

/// A reference from a feature to an entity it uses as input.
///
/// With an empty vertex it designates the entity itself. With a vertex
/// it designates a point computed from the entity, such as the center of
/// a circle or the start of a line: vertices have no identifier and are
/// addressed this way. Identifier zero designates the fixed frame:
/// vertex "origin", or "x-axis" and "y-axis" for its axes.
struct DP_API Ref {
    Id id = 0;          ///< The referenced entity, zero for the frame.
    std::string vertex; ///< Empty, or the name of a vertex of it.

    /// Equality of target and vertex.
    bool operator==(const Ref &) const = default;
};

// @impl 0f87-6b1c-26e7-0de1
/// A custom attribute of a feature, besides its type's own settings.
///
/// Its type is "integer", "real", "length" (in the drawing unit),
/// "angle" (in degrees), "boolean" or "text"; its value is a JSON
/// number, boolean or string accordingly.
struct DP_API Attribute {
    std::string name;    ///< Unique among the feature's attributes.
    std::string type;    ///< One of attributeTypes().
    nlohmann::json value; ///< Of that type.

    /// Equality of name, type and value.
    bool operator==(const Attribute &) const = default;
};

/// The types an attribute can have, in the order a user picks from.
DP_API const std::vector<std::string> &attributeTypes();

/// A value read as an attribute of a type: a JSON value of that type,
/// or a text as typed ("12", "1.5 in", "30 deg", "yes"). A length
/// without unit is in the drawing unit, an angle in degrees. Any value
/// reads as text.
/// @throws dp::Error "bad-value" or "unknown-unit"
DP_API nlohmann::json attributeValue(const nlohmann::json &value,
                                     const std::string &type,
                                     const std::string &drawingUnit);

// @impl 0f87-6b1c-26e7-7408
/// A feature's graphics, checked: an object with any of "color"
/// ("#rrggbb"), "line" ("solid", "dash", "dot", "dash-dot",
/// "dash-dot-dot"), "width" (screen pixels, 0.25 to 20), "point"
/// ("cross", "plus", "dot", "big-dot", "circle", "square", or "svg"
/// with "marker", a symbol's key) and "size" (screen pixels, 1 to 400).
/// A point's "annotation" is a marker annotation: {"symbol": key,
/// "offset": [x, y], "unit": "px" or "drawing" (of the offset and the
/// size), "size": its height, "leader": a line from the point to it}.
/// What is absent takes the default.
/// @throws dp::Error "bad-style"
DP_API void checkStyle(const nlohmann::json &style);

// @impl 0f87-6b1c-3f2d-be22
/// The keys of the symbols a style uses.
DP_API std::vector<std::string> symbolKeys(const nlohmann::json &style);

/// One feature: a point, a line, a constraint, an annotation, a guide.
///
/// A feature is data only. Its behaviour comes from its FeatureType,
/// provided by a plugin and found in the Registry by the type name.
struct DP_API Feature {
    Id id = 0;                 ///< Stable identifier, zero until added.
    std::string type;          ///< Name of its FeatureType.
    std::string name;          ///< Unique name; empty when anonymous.
    bool anonymous = false;    ///< Created implicitly, with no name.
    bool construction = false; ///< A construction entity.
    bool active = true;        ///< Inactive features are ignored.
    /// Hidden: drawn, and offered to a click, only in the hidden world.
    bool hidden = false;
    Id layer = 0;              ///< The layer it is on (Document::add).
    std::vector<double> params; ///< Solver variables, in type order.
    std::vector<Ref> refs;     ///< Inputs, in type order.
    /// Curves a point is anchored to: it stays on each of them. An
    /// anchor is neither an input nor a constraint: removing the curve
    /// frees the point, which stays in place. Two anchors make the point
    /// their intersection.
    std::vector<Ref> anchors;
    nlohmann::json props = nlohmann::json::object(); ///< Type settings.
    /// The user's own attributes, in the order they were added.
    std::vector<Attribute> attributes;
    /// Its graphics (checkStyle); empty for the defaults.
    nlohmann::json style = nlohmann::json::object();

    /// The attribute of a name, or null.
    const Attribute *attribute(const std::string &name) const;

    /// Equality of every field.
    bool operator==(const Feature &) const = default;
};

/// Serializes a reference: "<id>", {"id": "<id>", "vertex": "..."} or
/// {"frame": "origin" | "x-axis" | "y-axis"}.
DP_API nlohmann::json refToJson(const Ref &ref);

/// Reads a reference written as refToJson writes it.
/// @throws dp::Error "bad-ref"
DP_API Ref refFromJson(const nlohmann::json &j);

/// Serializes a feature, its identifiers as strings.
DP_API nlohmann::json featureToJson(const Feature &feature);

/// Reads a feature written by featureToJson.
/// @throws dp::Error "bad-feature"
DP_API Feature featureFromJson(const nlohmann::json &j);

} // namespace dp
