/// @file Candidates.h
/// What a point input can be at a place: the candidates of input.candidates.
#pragma once

#include <dp/Geometry.h>

#include <nlohmann/json.hpp>

namespace dp {

class Document;

/// The candidates for a point input at a position, within a tolerance
/// (drawing units), fewest degrees of freedom first, then nearest; and
/// the features under the position, nearest first.
nlohmann::json inputCandidates(const Document &doc, Vec2 at, double tol);

} // namespace dp
