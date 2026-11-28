cmake_minimum_required(VERSION 3.22)
project(ScumDbApi LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Static CRT: the DLL must not depend on any VC++ runtime DLLs being present,
# it gets loaded into the SCUM server process.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

add_library(ScumDbApi SHARED
    src/dllmain.cpp
    src/mod.cpp
    src/config.cpp
    src/logger.cpp
    src/db.cpp
    src/http_server.cpp
    src/mcp.cpp
    src/pages.cpp
    third_party/sqlite3.c
)

# UE4SS expects the file to be named main.dll inside dlls/
set_target_properties(ScumDbApi PROPERTIES OUTPUT_NAME "main" PREFIX "")

target_include_directories(ScumDbApi PRIVATE src third_party)

target_compile_definitions(ScumDbApi PRIVATE
    _CRT_SECURE_NO_WARNINGS
    NOMINMAX
    WIN32_LEAN_AND_MEAN
)

# ws2_32: Winsock for cpp-httplib; bcrypt: BCryptGenRandom for API key generation
target_link_libraries(ScumDbApi PRIVATE ws2_32 bcrypt)

if(MSVC)
    # sqlite3.c is noisy under /W4; keep warnings reasonable for our own code.
    set_source_files_properties(third_party/sqlite3.c PROPERTIES COMPILE_FLAGS "/W0")
    target_compile_options(ScumDbApi PRIVATE /W3 /MP)
endif()

# Test harness: loads the DLL like UE4SS does, so endpoints can be tested
# without the game server.
add_executable(test_loader test/test_loader.cpp)

# Convenience: copy the built DLL into a deployable mod folder layout.
# cmake --build build --target package  ->  dist/ScumDbApi/dlls/main.dll
add_custom_target(package
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/dist/ScumDbApi/dlls"
    COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE:ScumDbApi>" "${CMAKE_BINARY_DIR}/dist/ScumDbApi/dlls/main.dll"
    DEPENDS ScumDbApi
)
