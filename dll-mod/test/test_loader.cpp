// Test harness: loads the mod DLL the same way UE4SS does (LoadLibrary +
// start_mod) so endpoints can be tested without running the game server.
//
// Usage: test_loader.exe [path-to-main.dll]
// The mod resolves its config and database paths relative to real locations;
// for testing, put config.json next to the DLL or let it auto-generate.

#include <Windows.h>

#include <cstdio>
#include <string>

int wmain(int argc, wchar_t** argv) {
    const wchar_t* dll_path = argc > 1 ? argv[1] : L"main.dll";

    HMODULE h = LoadLibraryW(dll_path);
    if (!h) {
        std::printf("LoadLibrary failed for '%ls', error %lu\n", dll_path, GetLastError());
        return 1;
    }

    using StartFn = void* (*) ();
    using UninstallFn = void (*)(void*);

    auto start = reinterpret_cast<StartFn>(GetProcAddress(h, "start_mod"));
    auto uninstall = reinterpret_cast<UninstallFn>(GetProcAddress(h, "uninstall_mod"));
    if (!start || !uninstall) {
        std::printf("missing exports (start_mod/uninstall_mod)\n");
        return 1;
    }

    void* mod = start();
    std::printf("start_mod returned %p (nullptr is expected and fine)\n", mod);
    std::printf("mod running - test the endpoints. Stop with CTRL+C / kill.\n");
    std::fflush(stdout);

    // Sleep forever: stdin may be at EOF in non-interactive shells, so we
    // cannot rely on getchar(). The harness is meant to be killed.
    while (true) {
        Sleep(1000);
    }

    return 0;
}
