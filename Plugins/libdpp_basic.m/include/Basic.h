/// @file Basic.h
/// Private declarations of the basic plugin.
#pragma once

#include <dp/Document.h>
#include <dp/Error.h>
#include <dp/Evaluator.h>
#include <dp/FeatureType.h>
#include <dp/Registry.h>

#include <string>

namespace dp::basic {

/// Registers the geometry types: point, line, circle, arc, guide, text.
void registerGeometry(Registry &registry);

/// Registers the constraint and dimension types.
void registerConstraints(Registry &registry);

/// Registers the tools: the constraint and annotation toolbar buttons.
void registerTools(Registry &registry);

/// Throws a "bad-feature" error about a feature.
[[noreturn]] void badFeature(const Feature &f, const std::string &why);

/// Checks the number of references of a feature.
void expectRefs(const Feature &f, std::size_t min, std::size_t max);

/// Registers the geometric operations and copy commands.
void registerOperations(Registry &registry);

/// Registers the walls and openings: their types and commands.
void registerWalls(Registry &registry);

/// The line a wall or a face of one is on, or the feature itself.
Id axisOf(const Document &doc, Id id);

/// The wall on a line, active or not as it is; none if it has none.
const Feature *wallOn(const Document &doc, Id line);

/// Adds a wall on a line, and its faces, like a wall given: its width,
/// side and graphics. It is on the line's layer, hidden as it is.
Id addWall(Document &doc, Id line, const Feature &like);

/// Puts the openings of a wall on the walls made of its line's parts,
/// each on the one it is on.
/// @throws dp::Error "opening-there" when one is on two
void shareOpenings(Document &doc, Id wall, const std::vector<Id> &parts);

/// Adds an opening like one given, in the same wall, moved by some
/// displacement along it.
Id addOpeningLike(Document &doc, Id opening, Vec2 by);

/// The position of a feature's first geometric input: 1 when its first
/// input is the operation that produced it (props.operation), else 0.
std::size_t firstInput(const Feature &f);

/// The geometric inputs of a feature, without the operation.
std::vector<Ref> inputs(const Feature &f);

/// The unit direction of a line.
/// @throws dp::Error "degenerate" when its points coincide
Vec2 direction(const Line &l);

/// The signed distance from a point to a line, positive on the left.
double signedDistance(Vec2 p, const Line &l);

/// An angle in radians brought into (-pi, pi].
double wrapAngle(double rad);

} // namespace dp::basic
