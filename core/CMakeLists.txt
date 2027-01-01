cmake_minimum_required(VERSION 3.21)
project(LegendBlack2Core LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(LEGEND_CORE_ONLY "Build only legend_coop_core without fetching upstream melonDS" OFF)
option(LEGEND_BUILD_TESTS "Build C++ headless boot and 2P Co-op test runner" OFF)

# Portable C++17 Co-op Engine shared identically by iOS (arm64) and Android NDK (arm64-v8a)
add_library(legend_coop_core STATIC
    src/ShadowWorldManager.cpp
    src/CoopProtocol.cpp
    src/CoopTransportSocket.cpp
    src/Gen5PartyCrypto.cpp
    src/CoopRomPatcher.cpp
    src/CoopMemoryBridge.cpp
)

target_include_directories(legend_coop_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

if (WIN32)
    target_link_libraries(legend_coop_core PUBLIC ws2_32)
endif()

add_library(legend_melonds_bridge STATIC
    src/MelonDSiOSBridge.cpp
    src/MelonPlatformIOS.cpp
)
target_link_libraries(legend_melonds_bridge PUBLIC legend_coop_core)

if (NOT LEGEND_CORE_ONLY)
    include(FetchContent)
    # Upstream melonDS 1.0 configured for non-jailbroken iOS (NO JIT: Cached Interpreter + SoftRenderer)
    set(ENABLE_JIT OFF CACHE BOOL "" FORCE)
    set(ENABLE_JIT_PROFILING OFF CACHE BOOL "" FORCE)
    set(ENABLE_OGLRENDERER OFF CACHE BOOL "" FORCE)
    set(BUILD_QT_SDL OFF CACHE BOOL "" FORCE)
    set(ENABLE_GDBSTUB OFF CACHE BOOL "" FORCE)
    set(ENABLE_LTO OFF CACHE BOOL "" FORCE)
    set(ENABLE_LTO_RELEASE OFF CACHE BOOL "" FORCE)

    FetchContent_Declare(
        melonds
        GIT_REPOSITORY https://github.com/melonDS-emu/melonDS.git
        GIT_TAG 1.0
        GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(melonds)

    target_compile_definitions(legend_melonds_bridge PUBLIC LEGEND_WITH_MELONDS=1)
    target_link_libraries(legend_melonds_bridge PUBLIC core)
    target_include_directories(legend_melonds_bridge PUBLIC ${melonds_SOURCE_DIR}/src)
endif()

if (LEGEND_BUILD_TESTS)
    add_executable(headless_boot_and_coop_test
        tests/headless_boot_and_coop_test.cpp
    )
    target_link_libraries(headless_boot_and_coop_test PRIVATE legend_melonds_bridge)
endif()
