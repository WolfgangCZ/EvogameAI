cmake_minimum_required(VERSION 3.20)
project(evo_sim C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# Single-config generators (MinGW Makefiles, Ninja, Unix Makefiles) ignore
# `--config`; the build type is fixed at configure time. Default to Release.
get_property(EVO_MULTI_CONFIG GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(NOT EVO_MULTI_CONFIG AND NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# Put the exe in build/<Config>/ for every generator, so paths match the docs.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/$<CONFIG>)

option(EVO_OPENMP "Parallelize per-cell passes with OpenMP" ON)
option(EVO_NATIVE "Optimize for this machine's CPU (-march=native, non-portable binary)" OFF)

# ── Fetch Raylib ──────────────────────────────────────────────────
include(FetchContent)

FetchContent_Declare(
    raylib
    GIT_REPOSITORY https://github.com/raysan5/raylib.git
    GIT_TAG        5.5
    GIT_SHALLOW    TRUE
)
set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(BUILD_GAMES    OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(raylib)

# ── Fetch raygui ──────────────────────────────────────────────────
FetchContent_Declare(
    raygui
    GIT_REPOSITORY https://github.com/raysan5/raygui.git
    GIT_TAG        4.0
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(raygui)

# ── Sources (explicit list: new files require editing this) ──────
set(SOURCES
    src/main.c
    src/bench.c
    src/chain.c
    src/env.c
    src/history.c
    src/inspector.c
    src/params.c
    src/render.c
    src/settings.c
    src/sim.c
    src/timer.c
    src/ui.c
    src/vesicle.c
)

add_executable(${PROJECT_NAME} ${SOURCES})
target_include_directories(${PROJECT_NAME} PRIVATE include ${raygui_SOURCE_DIR}/src)
target_link_libraries(${PROJECT_NAME} PRIVATE raylib)

if(WIN32)
    target_link_libraries(${PROJECT_NAME} PRIVATE opengl32 gdi32 winmm)
elseif(APPLE)
    target_link_libraries(${PROJECT_NAME} PRIVATE "-framework OpenGL" "-framework Cocoa" "-framework IOKit")
elseif(UNIX)
    target_link_libraries(${PROJECT_NAME} PRIVATE GL m pthread dl rt X11)
endif()

# ── Warnings ──────────────────────────────────────────────────────
target_compile_options(${PROJECT_NAME} PRIVATE
    $<$<C_COMPILER_ID:GNU,Clang>:-Wall -Wextra>
    $<$<C_COMPILER_ID:MSVC>:/W4>
)
# Standard fopen/sprintf instead of MSVC's non-portable *_s variants (C4996)
target_compile_definitions(${PROJECT_NAME} PRIVATE $<$<C_COMPILER_ID:MSVC>:_CRT_SECURE_NO_WARNINGS>)

# ── Release optimization ─────────────────────────────────────────
# -O3 / /O2: full optimization. Fast-math lets the compiler reorder float ops
# (we never rely on NaN/Inf or exact IEEE ordering in the sim).
target_compile_options(${PROJECT_NAME} PRIVATE
    $<$<AND:$<C_COMPILER_ID:GNU,Clang>,$<CONFIG:Release>>:-O3 -ffast-math>
    $<$<AND:$<C_COMPILER_ID:MSVC>,$<CONFIG:Release>>:/O2 /fp:fast>
)
# MinGW: link the GCC/OpenMP runtimes statically so the exe runs without
# libgomp-1.dll etc. on PATH (e.g. when started from Explorer).
if(MINGW)
    target_link_options(${PROJECT_NAME} PRIVATE -static)
endif()
if(EVO_NATIVE AND CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(${PROJECT_NAME} PRIVATE $<$<CONFIG:Release>:-march=native>)
endif()

# Link-time optimization (see GLOSSARY.md → LTO)
include(CheckIPOSupported)
check_ipo_supported(RESULT EVO_IPO_OK OUTPUT EVO_IPO_MSG)
if(EVO_IPO_OK)
    set_property(TARGET ${PROJECT_NAME} PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
endif()

# ── OpenMP ────────────────────────────────────────────────────────
if(EVO_OPENMP)
    find_package(OpenMP)
    if(OpenMP_C_FOUND AND MINGW)
        # OpenMP::OpenMP_C links libgomp.dll.a by full path, which -static can't
        # override; plain -fopenmp lets GCC pick the static libgomp.a instead.
        target_compile_options(${PROJECT_NAME} PRIVATE -fopenmp)
        target_link_options(${PROJECT_NAME} PRIVATE -fopenmp)
    elseif(OpenMP_C_FOUND)
        target_link_libraries(${PROJECT_NAME} PRIVATE OpenMP::OpenMP_C)
    else()
        message(WARNING "OpenMP not found: sense phase will run single-threaded")
    endif()
endif()
