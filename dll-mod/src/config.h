#pragma once

#include <map>
#include <string>
#include <filesystem>

namespace scumapi {

struct Config {
    std::string bind_ip = "127.0.0.1";
    int port = 8210;
    std::map<std::string, std::string> api_keys; // key -> label
    std::string db_path = "auto";                // "auto" or absolute path to SCUM.db
    int max_rows = 10000;                        // 0 = unlimited
    bool log_queries = true;
    bool mcp_enabled = true;

    // Derived, not serialized:
    std::filesystem::path mod_dir;   // folder containing config.json
    std::filesystem::path resolved_db_path;

    // Loads config.json from mod_dir. If missing, creates a default one with a
    // freshly generated random API key. Returns true on success.
    bool load_or_create(const std::filesystem::path& mod_dir_path, std::string& error_out);

    // Resolves db_path == "auto" against the server executable location.
    void resolve_db_path();
};

// Generates a cryptographically random hex key (32 chars).
std::string generate_api_key();

} // namespace scumapi
