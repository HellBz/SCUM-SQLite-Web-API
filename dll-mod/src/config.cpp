#include "config.h"

#include <Windows.h>
#include <bcrypt.h>

#include <fstream>
#include <sstream>

#include "../third_party/json.hpp"

namespace scumapi {

using nlohmann::json;

std::string generate_api_key() {
    unsigned char buf[16] = {0};
    if (BCryptGenRandom(nullptr, buf, sizeof(buf), BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) {
        // Fallback: less ideal, but better than nothing.
        for (size_t i = 0; i < sizeof(buf); ++i) {
            buf[i] = static_cast<unsigned char>(rand() % 256);
        }
    }
    static const char* hex = "0123456789abcdef";
    std::string out;
    out.reserve(sizeof(buf) * 2);
    for (unsigned char b : buf) {
        out.push_back(hex[b >> 4]);
        out.push_back(hex[b & 0x0F]);
    }
    return out;
}

static json default_config_json(const std::string& key) {
    json keys;
    keys[key] = "default";
    json j;
    j["bind_ip"] = "127.0.0.1";
    j["port"] = "auto";
    j["api_keys"] = keys;
    j["db_path"] = "auto";
    j["max_rows"] = 10000;
    j["log_queries"] = true;
    j["mcp_enabled"] = true;
    return j;
}

// Case-insensitive search for "-queryport=N" or "-port=N" style tokens in the
// process command line. Returns the parsed value or -1.
static int find_cmdline_port(const wchar_t* cmdline, const char* key) {
    // Tokenize on whitespace; compare case-insensitively against -<key>= / /<key>=
    std::wstring cl(cmdline);
    std::string needle = key;
    for (auto& c : needle) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

    size_t pos = 0;
    while (pos < cl.size()) {
        while (pos < cl.size() && iswspace(cl[pos])) ++pos;
        size_t end = pos;
        while (end < cl.size() && !iswspace(cl[end])) ++end;
        std::wstring token = cl.substr(pos, end - pos);
        pos = end;

        if (token.empty()) continue;
        // strip leading - or /
        size_t start = 0;
        while (start < token.size() && (token[start] == L'-' || token[start] == L'/')) ++start;

        std::string narrow;
        for (size_t i = start; i < token.size(); ++i) {
            narrow.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(token[i] & 0xFF))));
        }
        const std::string prefix = needle + "=";
        if (narrow.rfind(prefix, 0) == 0) {
            try {
                return std::stoi(narrow.substr(prefix.size()));
            } catch (...) {
                return -1;
            }
        }
    }
    return -1;
}

int derive_port_from_cmdline(std::string& explanation) {
    const wchar_t* cmdline = GetCommandLineW();

    const int query_port = find_cmdline_port(cmdline, "queryport");
    if (query_port > 0 && query_port < 65535) {
        explanation = "queryport " + std::to_string(query_port) + " from command line + 1";
        return query_port + 1;
    }

    const int game_port = find_cmdline_port(cmdline, "port");
    if (game_port > 0 && game_port < 65533) {
        explanation = "game port " + std::to_string(game_port) + " from command line + 3";
        return game_port + 3; // query is game+2, api is query+1
    }

    explanation = "no ports on command line, SCUM default (query 7779) + 1";
    return 7780;
}

void Config::resolve_port() {
    if (port_setting != "auto") {
        try {
            port = std::stoi(port_setting);
        } catch (...) {
            port = 7780;
        }
        return;
    }
    // explanation is logged by the caller via derive_port_from_cmdline side channel;
    // simple approach: resolve here, the mod logs the final port anyway.
    std::string why;
    port = derive_port_from_cmdline(why);
}

bool Config::load_or_create(const std::filesystem::path& mod_dir_path, std::string& error_out) {
    mod_dir = mod_dir_path;
    const auto config_file = mod_dir / "config.json";

    if (!std::filesystem::exists(config_file)) {
        // First run: create a default config with a random API key.
        const std::string key = generate_api_key();
        std::ofstream out(config_file);
        if (!out) {
            error_out = "cannot write " + config_file.string();
            return false;
        }
        out << default_config_json(key).dump(2) << "\n";
        out.close();
    }

    json j;
    try {
        std::ifstream in(config_file);
        if (!in) {
            error_out = "cannot open " + config_file.string();
            return false;
        }
        in >> j;
    } catch (const std::exception& e) {
        error_out = std::string("config.json parse error: ") + e.what();
        return false;
    }

    try {
        bind_ip = j.value("bind_ip", "127.0.0.1");
        // port accepts either a fixed number or "auto" (derive queryport+1)
        if (j.contains("port")) {
            if (j["port"].is_number_integer()) {
                port_setting = std::to_string(j["port"].get<int>());
            } else if (j["port"].is_string()) {
                port_setting = j["port"].get<std::string>();
            }
        }
        db_path = j.value("db_path", "auto");
        max_rows = j.value("max_rows", 10000);
        log_queries = j.value("log_queries", true);
        mcp_enabled = j.value("mcp_enabled", true);

        api_keys.clear();
        if (j.contains("api_keys") && j["api_keys"].is_object()) {
            for (auto& [k, v] : j["api_keys"].items()) {
                if (v.is_string()) {
                    api_keys[k] = v.get<std::string>();
                }
            }
        }
        if (api_keys.empty()) {
            error_out = "config.json: api_keys is empty - nobody would be able to authenticate";
            return false;
        }
    } catch (const std::exception& e) {
        error_out = std::string("config.json invalid values: ") + e.what();
        return false;
    }

    resolve_db_path();
    resolve_port();
    return true;
}

void Config::resolve_db_path() {
    if (db_path != "auto") {
        resolved_db_path = db_path;
        return;
    }

    // Auto-detect: <exe dir> is <server>\SCUM\Binaries\Win64, the database lives in
    // <server>\SCUM\Saved\SaveFiles\SCUM.db -> go two levels up, then into Saved\SaveFiles.
    wchar_t exe_path[MAX_PATH] = {0};
    GetModuleFileNameW(nullptr, exe_path, MAX_PATH);
    std::filesystem::path p(exe_path);
    auto dir = p.parent_path();              // Win64
    dir = dir.parent_path();                 // Binaries
    dir = dir.parent_path();                 // SCUM (game root)
    resolved_db_path = dir / "Saved" / "SaveFiles" / "SCUM.db";
}

} // namespace scumapi
