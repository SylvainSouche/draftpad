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

} // namespace dp
