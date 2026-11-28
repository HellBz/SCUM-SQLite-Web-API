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
    j["port"] = 8210;
    j["api_keys"] = keys;
    j["db_path"] = "auto";
    j["max_rows"] = 10000;
    j["log_queries"] = true;
    j["mcp_enabled"] = true;
    return j;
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
        port = j.value("port", 8210);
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
