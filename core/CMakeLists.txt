cmake_minimum_required(VERSION 3.28)

# Non-Windows: prefer Clang when no compiler was chosen (GCC also works: -DCMAKE_CXX_COMPILER=g++ or preset linux-gcc-rel).
if(NOT WIN32 AND NOT DEFINED CMAKE_CXX_COMPILER AND NOT DEFINED ENV{CXX})
    find_program(_ksp_clangxx NAMES clang++ clang++-20 clang++-19 clang++-18 clang++-17 clang++-16)
    find_program(_ksp_clang NAMES clang clang-20 clang-19 clang-18 clang-17 clang-16)
    if(_ksp_clangxx AND _ksp_clang)
        set(CMAKE_CXX_COMPILER "${_ksp_clangxx}")
        set(CMAKE_C_COMPILER "${_ksp_clang}")
    endif()
endif()

set(CMAKE_CXX_SCAN_FOR_MODULES OFF)  # no C++ modules: skip the dependency scan (needs clang-scan-deps)
project(kspcore
    VERSION 0.1.0
    DESCRIPTION "Engine-agnostic C++ reimplementation of the KSP 1.12.5 simulation core"
    LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Every test executable links the whole kspcore.lib with its debug info, 0.7 to 1.8 GB of memory per link.exe. Ninja starts as
# many links as compiles, which ran a 64 GB machine out of memory with two builds and an editor open: at most 4 links run together.
if(CMAKE_GENERATOR MATCHES "Ninja" AND NOT DEFINED CMAKE_JOB_POOL_LINK)
    set_property(GLOBAL PROPERTY JOB_POOLS ksp_link=4)
    set(CMAKE_JOB_POOL_LINK ksp_link)
endif()

# ---------------------------------------------------------------------------------------------------------------------
# Unreal Engine 5.8 link requirements (ue5/README.md "What the core must provide"), applied to EVERY configuration:
#   * release CRT DLL (/MD) even in Debug -> _ITERATOR_DEBUG_LEVEL=0 (UE never uses the debug CRT; LNK2038 otherwise)
#   * debug info embedded in the objects (/Z7) so kspcore.lib links without a separate PDB (no LNK4099)
#   * no /GL / LTCG (whole-program objects are toolset-version locked); CMake never adds it unless asked
#   * C++20
# ---------------------------------------------------------------------------------------------------------------------
# CMake puts /EHsc into CMAKE_CXX_FLAGS by default; kspcore targets get it from ksp_set_build_flags() instead, so
# the Unreal-like consumer test can build with exceptions disabled without D9025 overrides.
string(REPLACE "/EHsc" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreadedDLL")
set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "Embedded")
# no incremental linking: each of the test programs holds the whole library, and the linker's state files (*.ilk) took 35 GB per build folder
if(MSVC)
    string(REGEX REPLACE "/INCREMENTAL(:YES)?( |$)" "/INCREMENTAL:NO\\2" CMAKE_EXE_LINKER_FLAGS_RELWITHDEBINFO "${CMAKE_EXE_LINKER_FLAGS_RELWITHDEBINFO}")
    # Nor a *.pdb beside each of them (48 GB per build folder; kspcore.lib keeps its debug info, for Unreal). To debug a test program:
    # -DKSPCORE_TEST_PDB=ON. /OPT:NOICF, as with /debug: folded functions would make two different delegates equal.
    option(KSPCORE_TEST_PDB "write a *.pdb for every test program" OFF)
    if(NOT KSPCORE_TEST_PDB)
        string(REGEX REPLACE "/debug( |$)" "/OPT:REF /OPT:NOICF\\1" CMAKE_EXE_LINKER_FLAGS_RELWITHDEBINFO "${CMAKE_EXE_LINKER_FLAGS_RELWITHDEBINFO}")
    endif()
endif()
set(CMAKE_INTERPROCEDURAL_OPTIMIZATION OFF)

# Location of the sibling directories (harness/, decompiled/) of the KSP-UE5 project. core/ may also be checked out as a
# git worktree (core/.worktrees/<name>/), so walk up the parents until harness/compare/compare.py is found.
set(_ksp_root_guess "${CMAKE_CURRENT_SOURCE_DIR}/..")
set(_ksp_dir "${CMAKE_CURRENT_SOURCE_DIR}")
foreach(_ksp_i RANGE 4)
    cmake_path(GET _ksp_dir PARENT_PATH _ksp_dir)
    if(EXISTS "${_ksp_dir}/harness/compare/compare.py")
        set(_ksp_root_guess "${_ksp_dir}")
        break()
    endif()
endforeach()
set(KSP_PROJECT_ROOT "${_ksp_root_guess}" CACHE PATH "KSP-UE5 project root")
cmake_path(NORMAL_PATH KSP_PROJECT_ROOT)
set(KSP_HARNESS_DIR "${KSP_PROJECT_ROOT}/harness" CACHE PATH "Golden-output harness directory (read-only)")

# Game root for the tests: the committed mirror by default (testdata/GameData-mirror, built by tools/mk_gamedata_mirror.py),
# or a real install (-DKSP_GAMEDATA_ROOT=... at configure time, or env KSP_GAMEDATA_ROOT at run time, which wins).
set(KSP_GAMEDATA_ROOT "${PROJECT_SOURCE_DIR}/testdata/GameData-mirror" CACHE PATH "KSP game root the tests read (GameData/, Physics.cfg, PartDatabase.cfg)")

option(KSPCORE_BUILD_TESTS "Build unit tests and the golden gate" ON)
# Developer-only executables that no ctest test needs (tools/wp12 height oracle + benchmark). CI configures with OFF
# (run_tests.ps1 -Ci); golden_runner, save_corpus, libm_check and the capi_* programs are used by tests and always build.
option(KSPCORE_BUILD_DEV_TOOLS "Build the developer-only oracle/benchmark executables (wp12_height_oracle, wp12_bench)" ON)
# Precompiled headers (MSVC only; the Linux builds are untouched). Only a build-time speedup, no effect on code generation
# (/fp, /O, /arch and the rest come from ksp_set_build_flags). Default ON, except when a compiler launcher (ccache/sccache)
# is configured: ccache cannot cache /Yu//Yc compilations, so with a launcher the PCH is OFF and the cache does the work.
set(KSP_MSVC_LAUNCHER OFF)  # MSVC + ccache/sccache (CMake variable or the env var that initialises it)
if(MSVC AND (CMAKE_CXX_COMPILER_LAUNCHER OR CMAKE_C_COMPILER_LAUNCHER
             OR NOT "$ENV{CMAKE_CXX_COMPILER_LAUNCHER}" STREQUAL "" OR NOT "$ENV{CMAKE_C_COMPILER_LAUNCHER}" STREQUAL ""))
    set(KSP_MSVC_LAUNCHER ON)
endif()
if(MSVC AND NOT KSP_MSVC_LAUNCHER)
    set(_ksp_pch_default ON)
else()
    set(_ksp_pch_default OFF)
endif()
option(KSPCORE_PCH "Use precompiled headers for kspcore and kspcore_tests (MSVC)" ${_ksp_pch_default})
# The physics spikes under spikes/ (PHYSICS-SPIKE.md). Opt-in, OFF by default: the Jolt spike fetches Jolt Physics at a
# pinned release over the network at configure time. Presets `spike-jolt` / `spike-jolt-f32` build it in their own tree.
option(KSPCORE_BUILD_SPIKES "Build the physics spikes (spikes/jolt; fetches Jolt Physics)" OFF)
# The VS2013 CRT libm functions (cosh, sinh, pow, tanh, asin, atan, exp, atan2, tan, acos, log, log10): on Windows the
# default is to call msvcr120_clr0400.dll / msvcr120.dll; elsewhere (and with this option ON) the bit-exact portable
# software lift (src/dotnet/vs2013_libm_gen.cpp) is used. Env KSPCORE_LIBM_PORTABLE=1 forces it at run time.
option(KSP_LIBM_PORTABLE "Force the portable software libm (bit-exact VS2013 CRT lift) instead of loading msvcr120.dll" OFF)

# ---------------------------------------------------------------------------------------------------------------------
# kspcore's own compiler flags, applied PRIVATELY to kspcore's targets (never propagated to consumers, and consumers'
# flags never reach kspcore's objects). Floating point: IEEE semantics, no contraction (no FMA), SSE2 scalar float32 on
# x64 -- required for bit-exact float32 results and for the explicit Mono float rule (ksp/dotnet/mono_float.hpp).
# Unreal's Game target compiles its own code with /fp:fast; that is fine because UE only includes the C header
# include/kspcore/kspcore_c.h, which has no inline numerics.
# ---------------------------------------------------------------------------------------------------------------------
function(ksp_set_build_flags target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8 /EHsc /fp:precise /Zc:__cplusplus
                                                 /Zc:preprocessor /bigobj /MP)
        target_compile_definitions(${target} PRIVATE _ITERATOR_DEBUG_LEVEL=0 _CRT_SECURE_NO_WARNINGS NOMINMAX
                                                     WIN32_LEAN_AND_MEAN)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -ffp-contract=off -fno-fast-math)
    endif()
endfunction()

include(cmake/ksp_jolt.cmake)

add_subdirectory(src)

if(KSPCORE_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tools/golden_runner)
    add_subdirectory(tools/save_corpus)
    add_executable(libm_check tools/libm_check/main.cpp)
    target_link_libraries(libm_check PRIVATE kspcore)
    ksp_set_build_flags(libm_check)
    add_subdirectory(tests)
endif()

if(KSPCORE_BUILD_SPIKES)
    add_subdirectory(spikes/jolt)
    add_subdirectory(spikes/wheels)  # WHEEL-SPIKE.md: wheels / landing legs on the reduced model
endif()
