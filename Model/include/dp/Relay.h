/// @file Relay.h
/// Reaching a drawing already open: a client that only speaks on stdin
/// and stdout, as MCP clients start their servers, joined to the socket of
/// a running draftpad or dpserver.
#pragma once

#include <dp/Export.h>

#include <string>
#include <vector>

namespace dp {

// @impl 0f87-6b30-e7c2-6c1e
/// The default sockets of this user that answer, the latest first.
DP_API std::vector<std::string> liveSockets();

/// Passes what comes on in to the socket and what comes from it to out,
/// until either ends; what was asked before in ended is still answered.
/// @throws dp::Error "socket-failed" when nobody answers at path
DP_API void relay(const std::string &path, int in, int out);

} // namespace dp
