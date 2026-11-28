#include "mod.h"

#include <Windows.h>

#include <atomic>
#include <filesystem>
#include <thread>

#include "http_server.h"

namespace scumapi {

namespace {

ModState g_state;
std::atomic<bool> g_started{false};

// The mod directory is the parent of the "dlls" folder the DLL lives in
// (UE4SS layout: Mods/<ModName>/dlls/main.dll). When the DLL is loaded from
// anywhere else (e.g. the test harness), fall back to the DLL's own folder.
std::filesystem::path detect_mod_dir(void* module_handle) {
    wchar_t path[MAX_PATH] = {0};
    GetModuleFileNameW(static_cast<HMODULE>(module_handle), path, MAX_PATH);
    std::filesystem::path dll_path(path);
    const auto dll_dir = dll_path.parent_path();
    if (dll_dir.filename() == "dlls") {
        return dll_dir.parent_path();
    }
    return dll_dir;
}

} // namespace

ModState& state() { return g_state; }

void start(void* module_handle) {
    bool expected = false;
    if (!g_started.compare_exchange_strong(expected, true)) {
        return; // already running
    }

    const auto mod_dir = detect_mod_dir(module_handle);

    g_state.logger.init(mod_dir);
    g_state.logger.info(std::string("=== ") + kModName + " v" + kVersion + " starting ===");
    g_state.logger.info("mod dir: " + mod_dir.string());

    std::string error;
    if (!g_state.config.load_or_create(mod_dir, error)) {
        g_state.logger.error("failed to load config: " + error);
        return;
    }
    g_state.logger.info("db path: " + g_state.config.resolved_db_path.string());
    if (!std::filesystem::exists(g_state.config.resolved_db_path)) {
        g_state.logger.warn("SCUM.db not found at the resolved path - /query will fail until the "
                            "path is fixed in config.json");
    }

    std::thread([] {
        try {
            http::run_server();
        } catch (const std::exception& e) {
            g_state.logger.error(std::string("HTTP server thread died: ") + e.what());
        } catch (...) {
            g_state.logger.error("HTTP server thread died with an unknown exception");
        }
    }).detach();
}

void stop() {
    try {
        http::stop_server();
    } catch (...) {
    }
}

} // namespace scumapi
