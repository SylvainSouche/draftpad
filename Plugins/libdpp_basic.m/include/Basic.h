/// @file Basic.h
/// Private declarations of the basic plugin.
#pragma once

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
