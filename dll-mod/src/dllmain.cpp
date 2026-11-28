// Entry point of the ScumDbApi UE4SS mod.
//
// UE4SS loads Mods/<ModName>/dlls/main.dll and requires two exports:
// start_mod() and uninstall_mod(). Normally start_mod() returns a
// RC::CppUserModBase object - but UE4SS accepts nullptr (the DLL simply stays
// loaded and no engine callbacks fire). This mod does not interact with the
// Unreal Engine at all, so we deliberately avoid linking the UE4SS API and
// return nullptr. That keeps the DLL fully self-contained and independent of
// UE4SS versions.

#include <Windows.h>

#include "mod.h"

namespace {
HMODULE g_module = nullptr;
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID /*reserved*/) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
        g_module = hModule;
    }
    return TRUE;
}

extern "C" {

// UE4SS mod lifecycle exports. The exact signatures match what UE4SS looks up:
//   CppUserModBase* start_mod()
//   void uninstall_mod(CppUserModBase*)
// A pointer is a pointer at the ABI level; returning nullptr is handled
// gracefully by UE4SS (m_is_started = false, no further callbacks).

__declspec(dllexport) void* start_mod() {
    scumapi::start(g_module);
    return nullptr;
}

__declspec(dllexport) void uninstall_mod(void* /*mod*/) {
    scumapi::stop();
}

} // extern "C"
