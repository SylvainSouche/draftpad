/// @file Schema.h
/// The JSON Schema of a command's parameters, written with words: each
/// parameter says what it is, for scripts, agents and the manual.
#pragma once

#include <dp/Export.h>

#include <nlohmann/json.hpp>

#include <string>
#include <vector>

namespace dp::schema {

using json = nlohmann::json;

/// The parameters of a command: those given and no other; a call with an
/// unknown one, or without one of the required, is refused.
DP_API json object(json properties = json::object(),
                   std::vector<std::string> required = {});

/// @name Kinds of parameters, each with what it means
/// @{
DP_API json text(const std::string &what);
DP_API json flag(const std::string &what);
DP_API json number(const std::string &what);
/// A position in a list, from 0.
DP_API json index(const std::string &what);
/// A length or an angle: a number, in the drawing's unit or degrees, or
/// a text with its unit, "2 in".
DP_API json value(const std::string &what);
/// A place or a vector, [x, y], each a value.
DP_API json position(const std::string &what);
/// One of a few texts.
DP_API json oneOf(const std::vector<std::string> &values,
                  const std::string &what);
/// An array of things of one kind.
DP_API json list(json items, const std::string &what);
/// An object whose keys are explained in words.
DP_API json mapping(const std::string &what);
/// Anything else, explained in words.
DP_API json any(const std::string &what);
/// @}

/// @name Parameters that many commands share
/// @{
/// A feature, by id or name.
DP_API json feature(const std::string &what = "The feature");
/// Several of them.
DP_API json features(const std::string &what = "The features");
/// A point, line or curve used as an input.
DP_API json input(const std::string &what);
/// How a deletion deals with what depends on what it deletes.
DP_API json cascade();
DP_API json resolve();
/// @}

/// Checks a command's parameters against its schema: the names only,
/// their values being read by the command.
/// @throws dp::Error "bad-params", naming those it takes
DP_API void check(const std::string &command, const json &schema,
                  const json &params);

} // namespace dp::schema
