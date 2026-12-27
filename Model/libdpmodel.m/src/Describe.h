/// @file Describe.h
/// Features as the commands give them, and what several commands read of
/// them.
#pragma once

#include <dp/Feature.h>

#include <nlohmann/json.hpp>

#include <set>
#include <vector>

namespace dp {

class Document;
class Evaluator;
class Session;

/// A feature as the API gives it: as in the file, with its role, tab,
/// state, measure, vertices, areas and problem. Several described at one
/// time share an evaluator.
nlohmann::json describe(const Session &s, const Feature &f,
                        const Evaluator &ev);
nlohmann::json describe(const Session &s, const Feature &f);

/// Whether the last solve converged, and what it could not satisfy.
nlohmann::json solveSummary(const Session &s);

/// The features of params "ids".
std::set<Id> idsArg(const Document &doc, const nlohmann::json &params);

/// Attributes given as [{name, type, value}].
std::vector<Attribute> attributesArg(const Document &doc,
                                     const nlohmann::json &arg);

/// A style changed by the settings given: a null resets one; only
/// geometry and guides have one, only points markers. The symbols it
/// uses are copied into the drawing.
nlohmann::json styleArg(Session &s, const Feature &f, nlohmann::json style,
                        const nlohmann::json &arg);

} // namespace dp
