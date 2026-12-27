/// @file Documented.h
/// For tests: whether a command is documented, as every one must be.
#pragma once

#include <dp/Command.h>

#include <string>

namespace dp::testing {

/// What a command leaves unsaid: itself, or a parameter without a
/// description, or its refusal of unknown ones; empty when all is well.
inline std::string undocumented(const Command &c)
{
    if (c.description().empty())
        return c.name() + " has no description";
    const nlohmann::json schema = c.inputSchema();
    if (schema.value("additionalProperties", nlohmann::json(true)) != false)
        return c.name() + " takes unknown parameters";
    const nlohmann::json params =
        schema.value("properties", nlohmann::json::object());
    for (const auto &[key, value] : params.items())
        if (value.value("description", "").empty())
            return c.name() + " does not say what " + key + " is";
    return {};
}

} // namespace dp::testing
