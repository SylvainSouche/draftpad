/// @file JsonText.h
/// Reading JSON that comes from outside: a file, a client.
#pragma once

#include <dp/Export.h>

#include <nlohmann/json.hpp>

#include <string>

namespace dp {

/// How deep lists and objects may be inside one another. What is read is
/// then walked by functions that call themselves, a level a call.
constexpr int kMaxJsonDepth = 100;

/// Reads a JSON text, refused before it is when nested too deep.
/// @throws dp::Error "bad-json"
DP_API nlohmann::json parseJson(const std::string &text);

/// A JSON value as text to send, on one line unless given an indentation.
/// It can always be written: a byte that is not UTF-8, as an error's
/// message may quote from what was read, is replaced.
DP_API std::string textOf(const nlohmann::json &value, int indent = -1);

} // namespace dp
