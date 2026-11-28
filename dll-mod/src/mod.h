#pragma once

#include <atomic>
#include <chrono>
#include <string>

#include "config.h"
#include "logger.h"

namespace scumapi {

inline constexpr const char* kVersion = "2.0.0";
inline constexpr const char* kModName = "ScumDbApi";

// Central shared state of the mod. One global instance, owned by dllmain.
struct ModState {
    Config config;
    Logger logger;
    std::chrono::steady_clock::time_point started_at = std::chrono::steady_clock::now();
    std::chrono::system_clock::time_point started_at_wall = std::chrono::system_clock::now();
    std::atomic<unsigned long long> queries_total{0};
    std::atomic<unsigned long long> mcp_calls_total{0};
    std::atomic<bool> http_running{false};

    long long uptime_seconds() const {
        return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() -
                                                                started_at)
            .count();
    }

    std::string started_at_iso() const {
        const std::time_t t = std::chrono::system_clock::to_time_t(started_at_wall);
        std::tm tm{};
        gmtime_s(&tm, &t);
        char buf[32];
        std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &tm);
        return buf;
    }
};

// Starts the mod: loads config, opens logs, spawns the HTTP server thread.
// Called once from the exported start_mod(). Thread-safe to call multiple times;
// only the first call has an effect.
void start(void* module_handle);

// Stops the HTTP server. Called from uninstall_mod() (best effort).
void stop();

ModState& state();

} // namespace scumapi
