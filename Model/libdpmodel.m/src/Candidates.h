/// @file Candidates.h
/// What a point input can be at a place: the candidates of input.candidates.
#pragma once

#include <dp/Geometry.h>

#include <nlohmann/json.hpp>

namespace dp {

class Document;
struct Feature;

// @impl 0f87-6b1a-a49c-c727
/// What a click is offered, as the view shows it: the shown world or
/// the hidden one; the features of hidden layers or not; other tabs'
/// geometry or not.
struct Showing {
    bool hidden = false;    ///< The hidden world.
    bool allLayers = false; ///< Hidden layers too.
    bool otherTabs = true;  ///< Other tabs' geometry, to snap to.

    /// Whether a feature is offered.
    bool offers(const Document &doc, const Feature &f) const;
};

/// The candidates for a point input at a position, within a tolerance
/// (drawing units), fewest degrees of freedom first, then nearest; and
/// the features under the position, nearest first.
nlohmann::json inputCandidates(const Document &doc, Vec2 at, double tol,
                               const Showing &showing = {});

} // namespace dp
