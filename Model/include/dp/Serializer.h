/// @file Serializer.h
/// The native file format: plain JSON with a schema version.
#pragma once

#include <dp/Export.h>

#include <nlohmann/json.hpp>

namespace dp {

class Document;

/// The schema version this build writes, and the newest it reads.
inline constexpr int kSchemaVersion = 3;

/// Serializes a document.
DP_API nlohmann::json documentToJson(const Document &doc);

/// Serializes the tabs of a document with their layers, and which
/// layer of each is current.
DP_API nlohmann::json tabsToJson(const Document &doc);

/// Replaces a document's content with a serialized one, checking it.
/// @throws dp::Error "bad-file" or "unsupported-schema"
DP_API void documentFromJson(Document &doc, const nlohmann::json &j);

} // namespace dp
