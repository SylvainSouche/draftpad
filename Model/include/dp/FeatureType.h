/// @file FeatureType.h
/// The behaviour of a kind of feature, as provided by a plugin.
#pragma once

#include <dp/Export.h>
#include <dp/Feature.h>
#include <dp/Geometry.h>
#include <dp/Units.h>

#include <optional>
#include <string>
#include <vector>

namespace dp {

class Evaluator;

/// How a feature, or a reference to it, can be used by others.
enum class Shape {
    None,   ///< Not usable as geometry (a constraint, a text).
    Point,  ///< As a point.
    Line,   ///< As a line, finite or infinite.
    Circle  ///< As a circle or an arc.
};

/// Describes one solver variable of a feature.
struct ParamSpec {
    std::string name; ///< Name shown in the parameter editor and API.
    ValueKind kind;   ///< How a value given with a unit is read.
};

/// What a property holds.
enum class PropKind {
    Flag,   ///< true or false.
    Number, ///< A number, in the drawing's unit or in degrees.
    Text,   ///< A text, or one of some choices.
    Place   ///< A place, [x, y].
};

/// Describes one property of a feature.
struct PropSpec {
    std::string name;
    PropKind kind;
    std::string description;
    /// The values a text can have; any, if there are none.
    std::vector<std::string> choices = {};
};

/// The behaviour of one kind of feature. Plugins provide every kind,
/// geometry and constraints alike, by registering a FeatureType.
///
/// A FeatureType holds no per-feature state: everything it needs is in
/// the Feature it is given, and in the Evaluator for the features it
/// references.
class DP_API FeatureType {
public:
    virtual ~FeatureType();

    /// Unique type name, such as "point" or "distance".
    virtual std::string name() const = 0;

    /// One-line description, for help and for MCP tool listings.
    virtual std::string description() const = 0;

    /// The role of a feature of this type. A dimension is a constraint
    /// or an annotation depending on its "constraint" property.
    virtual Role role(const Feature &f) const = 0;

    /// The solver variables of a feature, in the order of its params.
    virtual std::vector<ParamSpec> params(const Feature &f) const = 0;

    /// The properties a type gives a meaning to. The core refuses one
    /// that does not hold what it says, so that the type and those who
    /// draw it can read it as it is; others are kept, and mean nothing.
    virtual std::vector<PropSpec> props() const;

    /// Checks the properties a feature has against props().
    /// @throws dp::Error "bad-feature"
    void checkProps(const Feature &f) const;

    /// What the "value" property measures, for unit conversion.
    virtual ValueKind valueKind(const Feature &f) const;

    /// The properties that hold values, for unit conversion: "value"
    /// by default, of valueKind.
    virtual std::vector<std::pair<std::string, ValueKind>>
    valueProps(const Feature &f) const;

    /// Checks a feature's references and properties, the referenced
    /// features being available through the evaluator.
    /// @throws dp::Error "bad-feature" when they do not fit the type
    virtual void validate(const Feature &f, const Evaluator &ev) const;

    /// How far the drawing moves when each param changes by one, so that
    /// the solver can prefer the least displacement. By default 1 for a
    /// length and pi/180 (one degree at radius one) for an angle; a type
    /// with a radius scales its angles by it.
    virtual std::vector<double> displacementWeights(
        const Feature &f, const Evaluator &ev) const;

    /// Moves a copy of a feature by an affine map, for duplicate, paste
    /// and symmetry: its own params only, its inputs being moved with
    /// it. A map that mirrors must keep the feature's orientation right.
    /// @throws dp::Error "not-copyable" by default
    virtual void transform(Feature &f, const Affine &map) const;

    /// How the feature can be used by others.
    virtual Shape shape(const Feature &f) const;

    /// The position of a feature whose shape is Point.
    virtual Vec2 point(const Feature &f, const Evaluator &ev) const;

    /// The line of a feature whose shape is Line.
    virtual Line line(const Feature &f, const Evaluator &ev) const;

    /// The circle of a feature whose shape is Circle.
    virtual Circle circle(const Feature &f, const Evaluator &ev) const;

    // @impl 0f87-6b22-88ef-7110
    /// The areas a feature covers, such as a wall's stretches between
    /// its openings: polygons, counterclockwise; none by default.
    virtual std::vector<std::vector<Vec2>>
    areas(const Feature &f, const Evaluator &ev) const;

    /// Whether a feature is a part of its first input, as a face and an
    /// opening are of their wall: it lasts as long as that does, whether
    /// or not it is used, goes with it, and follows its layer and
    /// whether it is hidden. Otherwise an anonymous feature goes when
    /// nothing uses it any more.
    virtual bool isPart(const Feature &f) const;

    // @impl 0f87-6b23-d30e-854b
    /// Why a feature that is valid cannot be what it says now, such as
    /// an opening wider than its wall; empty when all is well.
    virtual std::string problem(const Feature &f,
                                const Evaluator &ev) const;

    /// Moves a feature by its own params as far as it goes along a
    /// displacement, as an opening slides in its wall; false, changing
    /// nothing, when it moves by its inputs: the default.
    virtual bool drag(Feature &f, Vec2 by, const Evaluator &ev) const;

    /// The names of the vertices of a feature, such as "center".
    virtual std::vector<std::string> vertices(const Feature &f) const;

    /// The position of a named vertex of a feature.
    /// @throws dp::Error "unknown-vertex"
    virtual Vec2 vertex(const Feature &f, const std::string &which,
                        const Evaluator &ev) const;

    /// The input a named vertex is, when it is one: the start of a line
    /// is its first point. A vertex that is no input has none.
    virtual std::optional<Ref> vertexPoint(const Feature &f,
                                           const std::string &which) const;

    /// The number of solver equations the feature contributes; zero for
    /// anything that is not an active constraint. It may depend on the
    /// shapes of the references, such as point-point or point-curve.
    virtual int equationCount(const Feature &f,
                              const Evaluator &ev) const;

    // @impl 0f87-6b21-165f-64bc
    /// How many of the last of those equations may follow from other
    /// constraints without the drawing being over-constrained: the
    /// distance between two lines keeps them parallel, whether or not
    /// they are already. Zero by default.
    virtual int impliedEquations(const Feature &f,
                                 const Evaluator &ev) const;

    /// Writes the residuals of the feature's equations, each zero when
    /// satisfied, into out[0 .. equationCount(f) - 1].
    virtual void residuals(const Feature &f, const Evaluator &ev,
                           double *out) const;

    /// Completes a feature being created from the current geometry, for
    /// example a dimension given no value takes the measured one.
    virtual void complete(Feature &f, const Evaluator &ev) const;

    /// The params a constraint keeps when it is created or its value
    /// changed, as (feature, param index): what it does not measure. A
    /// radius keeps its circle's center. They are released if the
    /// constraints cannot be satisfied otherwise.
    virtual std::vector<std::pair<Id, std::size_t>>
    kept(const Feature &f, const Evaluator &ev) const;

    /// The value a dimension measures on the current geometry.
    virtual std::optional<double> measure(const Feature &f,
                                          const Evaluator &ev) const;

    // @impl 0f87-6b29-6dfd-c45d
    /// The features its geometry depends on besides its inputs and
    /// theirs, such as the walls that a face meets; those it may depend
    /// on do no harm. None by default. The solver takes a constraint to
    /// depend on nothing else.
    virtual std::vector<Id> dependencies(const Feature &f,
                                         const Evaluator &ev) const;
};

} // namespace dp
