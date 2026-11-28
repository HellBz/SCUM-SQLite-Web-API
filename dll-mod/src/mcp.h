#pragma once

#include <optional>
#include <string>

#include "../third_party/json.hpp"

namespace scumapi::mcp {

// Handles one JSON-RPC message of the MCP protocol (Streamable HTTP transport).
// Returns std::nullopt for notifications (which must be answered with HTTP 202
// and no body), otherwise the JSON-RPC response object.
//
// Never throws: all errors are encoded as JSON-RPC error responses.
std::optional<nlohmann::json> handle_message(const std::string& body);

} // namespace scumapi::mcp
