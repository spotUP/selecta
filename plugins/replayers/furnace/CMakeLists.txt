# Furnace replayer (I430): the headless Furnace engine (tildearrow/furnace, pinned in third_party/furnace/REVISION),
# the engine bbmp uses for its furnace backend. Furnace is GPL-2.0-or-later (see LICENSE), so the module ships as its
# own loadable module under SELECTA_GPL_PLUGINS=ON with the same opt-in as libvgm and AdPlug; the MIT core never links
# it. Built without GUI, SDL, JACK, PortAudio, RtMidi and libsndfile: the engine runs on its dummy audio backend.
enable_language(CXX)
if(SEL_AMIGA)
  # The Amiga toolchain has no libz: the zlib calls (fileOpsCommon.cpp inflate) go to the vendored miniz through the bbmp_ptk shim header.
  set(FURNACE_ZLIB_INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}/../bbmp_ptk/ptk_zlib" "${PROJECT_SOURCE_DIR}/third_party/miniz")
  set(FURNACE_ZLIB_LIBS selecta_archive)
else()
  find_package(ZLIB REQUIRED)
  set(FURNACE_ZLIB_INCLUDES ${ZLIB_INCLUDE_DIRS})
  set(FURNACE_ZLIB_LIBS ${ZLIB_LIBRARIES})
endif()
set(FURNACE_DIR "${PROJECT_SOURCE_DIR}/third_party/furnace")
include("${CMAKE_CURRENT_SOURCE_DIR}/sources.cmake")

add_library(furnace_engine STATIC EXCLUDE_FROM_ALL ${FURNACE_SOURCES} "${FURNACE_DIR}/extern/fmt/src/format.cc")
target_include_directories(furnace_engine SYSTEM PUBLIC
    "${FURNACE_DIR}/src"
    "${FURNACE_DIR}/src/icon"
    "${FURNACE_DIR}/extern/IconFontCppHeaders"
    "${FURNACE_DIR}/extern/blip_buf"
    "${FURNACE_DIR}/extern/vgsound_emu-modified"
    "${FURNACE_DIR}/extern/fmt/include"
    ${FURNACE_ZLIB_INCLUDES})
# Upstream code is not clean under the project's -Wall -Wextra -Werror -pedantic; third-party, so warnings are off.
# The three forced includes are the ones bbmp also needs for current compilers (upstream relies on transitive ones).
target_compile_options(furnace_engine PRIVATE -w -fvisibility=hidden
    "$<$<COMPILE_LANGUAGE:CXX>:SHELL:-include climits>"
    "$<$<COMPILE_LANGUAGE:CXX>:SHELL:-include cstdint>"
    "$<$<COMPILE_LANGUAGE:CXX>:SHELL:-include cstring>")
set_target_properties(furnace_engine PROPERTIES CXX_STANDARD 14 C_STANDARD 99)

if(SEL_AMIGA)
  # I427e/I1503A: an on-demand LoadSeg module (Players/sel_furnace); the registry links only probe.c as the manifest. amiga_thread/ holds single-thread
  # stand-ins for <mutex>, <thread>, <condition_variable>, <future> (the dummy audio backend needs no threads). The module links
  # with the C driver: libstdc++ is named here.
  target_include_directories(furnace_engine BEFORE PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/amiga_thread")
  # gnu++14 for M_PI; its predefined `amiga` macro (=1) is undefined because the engine has a member named DivInstrument::amiga.
  set_target_properties(furnace_engine PROPERTIES CXX_EXTENSIONS ON)
  target_compile_options(furnace_engine PRIVATE -Uamiga)
  # reSIDfp throws SIDError on a bad chip model; keep exceptions on for that one file only.
  set_source_files_properties("${FURNACE_DIR}/src/engine/platform/sound/c64_fp/SID.cpp" PROPERTIES COMPILE_OPTIONS -fexceptions)
  sel_add_plugin(furnace 1 adapter.c shim.cpp probe.c AMIGA_MANIFEST probe.c THIRD_PARTY_INCLUDES "${FURNACE_DIR}/src")
  target_include_directories(sel_seg_furnace BEFORE PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/amiga_thread")
  target_compile_options(sel_seg_furnace PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-w> $<$<COMPILE_LANGUAGE:CXX>:-Uamiga>)
  set_target_properties(sel_seg_furnace PROPERTIES CXX_STANDARD 14)
  target_link_libraries(sel_seg_furnace PRIVATE furnace_engine ${FURNACE_ZLIB_LIBS} stdc++)
else()
  set_target_properties(furnace_engine PROPERTIES POSITION_INDEPENDENT_CODE ON)
  set(SEL_MODULE_OUTPUT_DIR "${CMAKE_BINARY_DIR}/modules")
  sel_add_plugin(furnace 1 MODULE adapter.c shim.cpp probe.c THIRD_PARTY_INCLUDES "${FURNACE_DIR}/src")
  target_include_directories(sel_module_furnace PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(sel_module_furnace PRIVATE furnace_engine ${FURNACE_ZLIB_LIBS} ${CMAKE_CXX_IMPLICIT_LINK_LIBRARIES})
  set_target_properties(sel_module_furnace PROPERTIES CXX_STANDARD 14)
endif()
