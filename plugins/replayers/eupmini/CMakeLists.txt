# EUPPlayer replayer (I701): FM Towns Euphony (.eup) songs through eupmini (Tomoaki Hayasaka's EUPPlayer with the
# Win32/SDL ports by Delmonta and Giangiacomo Zaffini, third_party/eupmini). GPL-2.0, so it is its own loadable module
# under SELECTA_GPL_PLUGINS; the MIT core never links it. Amiga: the tick buffer is a file in T:
# (I1503A); the upstream /dev/port TownsFm class is never instantiated (the shim drives EUP_TownsEmulator).
enable_language(CXX)
set(EUP_DIR "${PROJECT_SOURCE_DIR}/third_party/eupmini")
add_library(eupmini_engine STATIC EXCLUDE_FROM_ALL
  "${EUP_DIR}/eupplayer.cpp" "${EUP_DIR}/eupplayer_townsEmulator.cpp" "${EUP_DIR}/eupplayer_townsInternal.cpp" "${EUP_DIR}/sintbl.cpp")
# sdl_shim/SDL.h stubs the SDL_Delay spin-wait of the upstream ring buffer; the output goes to a FILE, never SDL.
target_include_directories(eupmini_engine PUBLIC "${EUP_DIR}")
target_include_directories(eupmini_engine PRIVATE "${EUP_DIR}/sdl_shim")
target_compile_definitions(eupmini_engine PRIVATE EUPPLAYER_LITTLE_ENDIAN=1)
target_compile_options(eupmini_engine PRIVATE -w -fvisibility=hidden)
set_target_properties(eupmini_engine PROPERTIES POSITION_INDEPENDENT_CODE $<NOT:$<BOOL:${SEL_AMIGA}>> CXX_STANDARD 14)

set(SEL_MODULE_OUTPUT_DIR "${CMAKE_BINARY_DIR}/modules")
# Amiga: LoadSeg module sel_seg_eupmini with the probe.c manifest (I1503A).
if(SEL_AMIGA)
  set(EUPMINI_T sel_seg_eupmini)
  set(EUPMINI_KIND "")
  set(EUPMINI_MANIFEST AMIGA_MANIFEST probe.c)
  set(EUPMINI_CXXLIBS stdc++ m)
else()
  set(EUPMINI_T sel_module_eupmini)
  set(EUPMINI_KIND MODULE)
  set(EUPMINI_MANIFEST "")
  set(EUPMINI_CXXLIBS ${CMAKE_CXX_IMPLICIT_LINK_LIBRARIES})
endif()
sel_add_plugin(eupmini 1 ${EUPMINI_KIND} adapter.c probe.c shim.cpp ${EUPMINI_MANIFEST} THIRD_PARTY_INCLUDES "${EUP_DIR}")
if(SEL_AMIGA)
  target_compile_options(${EUPMINI_T} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-fexceptions>)
endif()
target_include_directories(${EUPMINI_T} PRIVATE "${EUP_DIR}/sdl_shim")
target_compile_definitions(${EUPMINI_T} PRIVATE EUPPLAYER_LITTLE_ENDIAN=1)
target_link_libraries(${EUPMINI_T} PRIVATE eupmini_engine ${EUPMINI_CXXLIBS})
set_target_properties(${EUPMINI_T} PROPERTIES CXX_STANDARD 14)
