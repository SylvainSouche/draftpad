/// @file Id.h
/// Stable 64-bit entity identifiers.
#pragma once

#include <dp/Export.h>

#include <cstdint>
#include <string>

namespace dp {

/// A stable, immutable entity identifier. Zero means "no entity".
/// Vertices have no identifier: they are addressed by a call instead.
using Id = std::uint64_t;

/// Produces unique 64-bit identifiers with the Snowflake layout:
/// 41 bits of milliseconds since 2026-01-01T00:00:00Z, 10 bits of
/// instance number (random per process) and 12 bits of sequence.
/// Identifiers from one process increase strictly, so their order is
/// the creation order.
class DP_API IdGenerator {
public:
    /// Returns a new identifier, never zero. Thread-safe.
    static Id next();
};

/// Formats an identifier as a decimal string, as stored in JSON:
/// JSON numbers lose precision above 2^53.
DP_API std::string idToString(Id id);

/// Parses a decimal identifier string.
/// @throws dp::Error "bad-id" when the text is not a valid identifier
DP_API Id idFromString(const std::string &text);

} // namespace dp
