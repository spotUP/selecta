# libvgm replayer (I431): libvgm (ValleyBell, pinned in third_party/libvgm/REVISION), the engine bbmp uses for vgm.
# Several sound cores are GPL-2.0-or-later (YM2413, YM2151, OPL, NES APU), so the module is GPL: it only ever builds
# as a loadable module, and only when SELECTA_GPL_PLUGINS=ON; the core binaries never link it. See LICENSE.
enable_language(CXX)
set(LIBVGM_DIR "${PROJECT_SOURCE_DIR}/third_party/libvgm")

set(BUILD_LIBAUDIO OFF CACHE BOOL "" FORCE)
set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(BUILD_PLAYER OFF CACHE BOOL "" FORCE)
set(BUILD_VGM2WAV OFF CACHE BOOL "" FORCE)
set(USE_SANITIZERS OFF CACHE BOOL "" FORCE)
set(LIBRARY_TYPE "STATIC" CACHE STRING "" FORCE)
if(SEL_AMIGA)
  # I1503A: libvgm's utils need zlib (DataLoader gzip); without an m68k zlib the plugin is skipped, not the whole configure.
  find_package(ZLIB QUIET)
  if(NOT ZLIB_FOUND)
    message(WARNING "libvgm: no zlib for the Amiga toolchain, Players/sel_libvgm not built (I1503A)")
    return()
  endif()
  set(UTIL_THREADING OFF CACHE BOOL "" FORCE) # OSThread/OSMutex/OSSignal (pthread) are unused by emu and player
  set(CMAKE_POSITION_INDEPENDENT_CODE OFF)    # m68k gcc 6.5 ICEs on -fPIC
else()
  set(CMAKE_POSITION_INDEPENDENT_CODE ON)
endif()
add_subdirectory("${LIBVGM_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/libvgm" EXCLUDE_FROM_ALL)

# Upstream code is not clean under the project's -Wall -Wextra -Werror -pedantic; third-party, so warnings are off
# (same as sid and zxtune).
foreach(lib vgm-utils vgm-emu vgm-player)
  target_compile_options(${lib} PRIVATE -w -fvisibility=hidden)
endforeach()

if(SEL_AMIGA)
  sel_add_plugin(libvgm 1 adapter.c shim.cpp AMIGA_MANIFEST manifest.c THIRD_PARTY_INCLUDES "${LIBVGM_DIR}")
  target_include_directories(sel_seg_libvgm PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
  target_compile_options(sel_seg_libvgm PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-fexceptions> $<$<COMPILE_LANGUAGE:CXX>:-w>)
  target_link_libraries(sel_seg_libvgm PRIVATE vgm-player vgm-emu vgm-utils stdc++ m)
  set_target_properties(sel_seg_libvgm PROPERTIES CXX_STANDARD 14)
  return()
endif()
set(SEL_MODULE_OUTPUT_DIR "${CMAKE_BINARY_DIR}/modules")
sel_add_plugin(libvgm 1 MODULE adapter.c shim.cpp THIRD_PARTY_INCLUDES "${LIBVGM_DIR}")
target_include_directories(sel_module_libvgm PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(sel_module_libvgm PRIVATE vgm-player vgm-emu vgm-utils ${CMAKE_CXX_IMPLICIT_LINK_LIBRARIES})
set_target_properties(sel_module_libvgm PROPERTIES CXX_STANDARD 14)
