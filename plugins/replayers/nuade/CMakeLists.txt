# selecta_nuade: the nuade framework (third_party/nuade, pinned submodule) with
# every player under players/*/nuade_player.cmake (NUADE_PLAYERS=all, a
# configure-time glob; no exclusion list). Built as C11 with nuade's own warning set; the
# project-wide -Werror -pedantic flags are for Selecta code, not vendored code.
# Not linked: nuade_mixer.c, nuade_song.c, nuade_io_default.c (Selecta supplies
# the mixer, the song source and the I/O; see design doc section 4).
# Also built for the 68k cross target (C11 on gcc 6.5, Phase 5).

set(NUADE_DIR "${SELECTA_NUADE_DIR}")
sel_require_submodule(SELECTA_NUADE_DIR third_party/nuade cmake/nuade_players.cmake)
set(NUADE_PLAYERS "all")
include("${NUADE_DIR}/cmake/nuade_players.cmake")

add_library(selecta_nuade STATIC
  "${NUADE_DIR}/src/nuade_registry.c"
  "${NUADE_DIR}/src/nuade_paula_channel.c"
  "${NUADE_DIR}/src/nuade_tracker.c"
  "${NUADE_DIR}/src/nuade_file_index.c"
  "${NUADE_DIR}/src/nuade_path.c"
  "${NUADE_DIR}/src/nuade_grid.c"
  "${NUADE_DIR}/src/nuade_viz.c"
  "${NUADE_DIR}/src/nuade_scheduler.c")
nuade_resolve_players(SEL_NUADE_PLAYER_DIRS)
nuade_add_players(selecta_nuade "${SEL_NUADE_PLAYER_DIRS}")
target_include_directories(selecta_nuade
  PUBLIC "${NUADE_DIR}/include"
  PRIVATE "${NUADE_DIR}/src")
set_target_properties(selecta_nuade PROPERTIES
  C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF
  COMPILE_OPTIONS "-Wall;-Wextra")
# libnix <string.h> declares concat(); nuade_path.c has a static one. Renamed
# per source file on the 68k build (our build file, no change to nuade).
if(SEL_AMIGA)
  set_source_files_properties("${NUADE_DIR}/src/nuade_path.c"
    PROPERTIES COMPILE_OPTIONS "-include;${PROJECT_SOURCE_DIR}/cmake/amiga_nuade_path.h")
endif()
if(UNIX OR SEL_AMIGA)
  target_link_libraries(selecta_nuade PUBLIC m)
endif()

# The adapter sees include/selecta plus nuade's public headers, nothing else
# (T7: the sdk-isolation target compiles it with exactly those two paths).
# On the Amiga (I427e4) nuade is an on-demand LoadSeg module (Players/sel_nuade): the registry links only manifest.c,
# with the lists from the committed manifest_lists.h; the players and the shim live in the module. The desktop lazy
# manifest (I1193b-M4) links the same unit into sel_manifest: nuade claims most of its songs by signature, not by name
# (selecta-test.mod is a FORM MODL that only openmpt claims by extension), so without the manifest's signature probe
# the name pass never asks nuade and picks a different player than a full module load does (I1541b).
set(SEL_NUADE_PLUGIN_SOURCES adapter.c manifest.c lists.c)
sel_add_plugin(nuade 1 ${SEL_NUADE_PLUGIN_SOURCES} MANIFEST manifest.c signatures.c scan_text.c
  THIRD_PARTY_INCLUDES "${NUADE_DIR}/include")
if(NOT SEL_AMIGA)
  # Writes manifest_lists.h for the Amiga manifest; test nuade-manifest-lists checks the committed copy.
  add_executable(nuade_manifest_lists manifest_lists_gen.c lists.c signatures.c)
  target_link_libraries(nuade_manifest_lists PRIVATE selecta_nuade)
endif()

# The players call nuade_voice_* and nuade_player*, defined in the shim. The
# shim is a third static target so the link graph is a DAG: plugin ->
# selecta_nuade -> sel_nuade_shim. It calls sel_voices through the pointer
# table it receives, never back into the plugin. Same include rule as the
# adapter, checked by sel_sdkcheck_nuade_shim under sdk-isolation (T7).
set(SEL_NUADE_SHIM_SOURCES voices_shim.c io_shim.c)
add_library(sel_nuade_shim STATIC ${SEL_NUADE_SHIM_SOURCES})
target_include_directories(sel_nuade_shim PRIVATE
  "${PROJECT_SOURCE_DIR}/include" "${NUADE_DIR}/include")
add_library(sel_sdkcheck_nuade_shim OBJECT EXCLUDE_FROM_ALL ${SEL_NUADE_SHIM_SOURCES})
set_target_properties(sel_sdkcheck_nuade_shim PROPERTIES INCLUDE_DIRECTORIES "")
target_include_directories(sel_sdkcheck_nuade_shim PRIVATE
  "${PROJECT_SOURCE_DIR}/include" "${NUADE_DIR}/include")
add_dependencies(sdk-isolation sel_sdkcheck_nuade_shim)
target_link_libraries(selecta_nuade PUBLIC sel_nuade_shim)
if(SEL_AMIGA)
  target_link_libraries(sel_seg_nuade PRIVATE selecta_nuade)
else()
  target_link_libraries(sel_plugin_nuade PUBLIC selecta_nuade)
endif()

# T27: the nuade link graph must be a DAG (plugin -> selecta_nuade ->
# sel_nuade_shim). selecta_nuade linking back into the plugin is the cycle
# that needed LINK_INTERFACE_MULTIPLICITY and made the host link warn.
get_target_property(_nuade_links selecta_nuade LINK_LIBRARIES)
if(_nuade_links AND "sel_plugin_nuade" IN_LIST _nuade_links)
  message(FATAL_ERROR "T27: selecta_nuade links sel_plugin_nuade; the nuade link graph has a cycle")
endif()
