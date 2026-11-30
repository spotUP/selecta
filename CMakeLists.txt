cmake_minimum_required(VERSION 3.20)

# Reuse object files across build trees and worktrees when ccache is installed
# (each agent worktree otherwise does a full rebuild). Set before project() so
# the launcher applies to every enabled language, toolchain files included.
find_program(SELECTA_CCACHE ccache)
if(SELECTA_CCACHE AND NOT DEFINED CMAKE_C_COMPILER_LAUNCHER)
  # I1404: base_dir + no cwd hash make the cache key path-independent, so a worktree at a new
  # absolute path hits objects built elsewhere; set here so it works without a global ccache.conf.
  set(_selecta_cc "${CMAKE_COMMAND};-E;env;CCACHE_BASEDIR=${CMAKE_CURRENT_SOURCE_DIR};CCACHE_NOHASHDIR=1;${SELECTA_CCACHE}")
  set(CMAKE_C_COMPILER_LAUNCHER "${_selecta_cc}" CACHE STRING "C compiler launcher")
  set(CMAKE_CXX_COMPILER_LAUNCHER "${_selecta_cc}" CACHE STRING "C++ compiler launcher")
endif()
project(selecta VERSION 0.0.1 LANGUAGES C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
# I694a: musl hides POSIX (clock_gettime, nanosleep, strdup, strtok_r) under -std=c99 as glibc does; the Emscripten build defines it everywhere.
# I1530g: the native Linux build (Raspberry Pi selecta-cli) needs the same, or usleep and friends are undeclared under -Werror.
if(EMSCRIPTEN OR CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_compile_definitions(_DEFAULT_SOURCE)
endif()
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  # I401: an unspecified host build is Release. The Debug default (no -O) made the live Mac window run the rasterizer unoptimised,
  # about 6 fps at 2560x1600. Debug stays one flag away (-DCMAKE_BUILD_TYPE=Debug, RULES.md) and cross builds keep their old default.
  if(CMAKE_CROSSCOMPILING)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
  else()
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
  endif()
endif()

# Rule 1 of RULES.md: C99, every warning an error, no VLAs or alloca.
# C only: the one C++ target (selecta_openmpt, vendored libopenmpt) must not
# inherit these.
add_compile_options("$<$<COMPILE_LANGUAGE:C>:-Wall;-Wextra;-Werror;-pedantic;-Wvla;-Wshadow;-Wstrict-prototypes>")
# I1530g: GCC only (native Pi build). Clang has no -Wformat-truncation, and the
# codebase cuts display strings with snprintf on purpose, so GCC's heuristic
# flagged ~30 intended cuts. It stays a warning so the sites remain listed.
# The Amiga m68k GCC predates -Wformat-truncation (GCC 7) and rejects the flag, so probe it.
include(CheckCCompilerFlag)
check_c_compiler_flag(-Wformat-truncation SEL_HAVE_WFORMAT_TRUNCATION)
if(CMAKE_C_COMPILER_ID STREQUAL "GNU" AND SEL_HAVE_WFORMAT_TRUNCATION)
  add_compile_options("$<$<COMPILE_LANGUAGE:C>:-Wno-error=format-truncation>")
endif()

# Tests run host binaries; a cross build cannot run them. T9 drives the
# Amiga binary from the host build directory instead.
if(SEL_AMIGA)
  set(SEL_BUILD_TESTS_DEFAULT OFF)
else()
  set(SEL_BUILD_TESTS_DEFAULT ON)
endif()
option(SEL_BUILD_TESTS "Build and register the ctest suite" ${SEL_BUILD_TESTS_DEFAULT})
# GPL-3 plugin modules (I427b): vendored GPL code builds only as loadable modules, never into the core binaries.
# I1075: dev and test builds carry every player, so the GPL modules build by default. They stay loadable modules, never linked into
# the core binaries.
option(SELECTA_GPL_PLUGINS "Build the GPL plugin modules (sndh, sid, ...) as loadable libraries" ON)
# I1075 / I427d D5: a release app is MIT. This leaves the GPL modules out of the app bundle (they still build, for the GPL archive).
# MSX driver binaries (I698): libkss wraps MGSDRV/MoonBlaster/MuSICA/OPLLDRV/MPK songs with driver binaries that carry no redistribution grant.
option(SELECTA_KSS_DRIVERS "Build the libkss replayer module, which ships the MSX driver binaries (MGSDRV, MoonBlaster, MuSICA, OPLLDRV, MPK, Kinrou)" ${SELECTA_GPL_PLUGINS})
option(SELECTA_RELEASE_MIT_ONLY "Release build: the macOS bundle holds only the MIT modules" OFF)
# I1082f: ThreadSanitizer build (use a separate build directory, e.g. build/tsan); the threaded engine tests report data races.
option(SELECTA_TSAN "Build everything with -fsanitize=thread" OFF)
if(SELECTA_TSAN)
  add_compile_options(-fsanitize=thread -g -fno-omit-frame-pointer)
  add_link_options(-fsanitize=thread)
endif()

include(cmake/selecta_submodules.cmake)
include(cmake/selecta_defs.cmake)
include(cmake/selecta_plugin.cmake)
include(cmake/selecta_lint.cmake)
include(cmake/selecta_desktop.cmake)
include(cmake/player_set_check.cmake)
sel_player_set_check()
include(cmake/selecta_sdk.cmake)

add_subdirectory(src)
add_subdirectory(plugins)
include(cmake/selecta_registry.cmake)
add_subdirectory(apps)
sel_make_manifest()
include(cmake/selecta_core_shared.cmake)

if(SEL_BUILD_TESTS)
  enable_testing()
  # I1025: the source plugin reachability probe (I517 phase 3) is a loadable module, never linked into selecta.
  # Tests that need it put SEL_TESTSRC_PLUGIN_DIR on $SELECTA_PLUGIN_PATH.
  if(NOT SEL_AMIGA AND NOT EMSCRIPTEN AND NOT WIN32)
    set(SEL_TESTSRC_PLUGIN_DIR "${PROJECT_BINARY_DIR}/test_modules")
    add_subdirectory(tests/sources/testsrc)
  endif()
  add_subdirectory(tests)
endif()
