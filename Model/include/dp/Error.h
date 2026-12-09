/// @file Error.h
/// The one exception type the core throws to its callers.
#pragma once

#include <dp/Export.h>

#include <nlohmann/json.hpp>

#include <stdexcept>
#include <string>

namespace dp {

/// An error with a stable machine-readable code, a human message and
/// optional structured data (for example the list of conflicts that
/// stopped a deletion). Codes are kebab-case, such as "unknown-feature".
class DP_API Error : public std::runtime_error {
public:
    /// Builds an error.
    /// @param code    stable kebab-case identifier of the error kind
    /// @param message human-readable explanation
    /// @param data    structured details, null when there are none
    Error(std::string code, const std::string &message,
          nlohmann::json data = nullptr);

    /// The stable identifier of the error kind.
    const std::string &code() const noexcept { return code_; }

    /// Structured details, null when there are none.
    const nlohmann::json &data() const noexcept { return data_; }

private:
    std::string code_;
    nlohmann::json data_;
};

} // namespace dp
