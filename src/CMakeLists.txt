# Platform families (I691c2): the extension -> family table and the majority tally, no dependencies. Linked by
# selecta_library and selecta_gui so neither depends on the other.
add_library(selecta_platform STATIC platform/platform.c)
target_include_directories(selecta_platform PUBLIC ${PROJECT_SOURCE_DIR}/include)
# I427f (design 2026-10-30-plugin-loader-sdk D6): with SELECTA_PLUGIN_LINK=MODULE the core is ONE shared library per process.
# The executable and every plugin module link it, so the source registry, plugin registry, engine and library state exist
# once. A static core would be embedded in each module and each copy would keep its own empty statics. The static libraries
# it absorbs are folded into it whole (cmake/selecta_core_shared.cmake). STATIC mode (Amiga, web, static test builds) is unchanged.
if(SELECTA_PLUGIN_LINK STREQUAL "MODULE")
  set(SEL_CORE_KIND SHARED)
else()
  set(SEL_CORE_KIND STATIC)
endif()
add_library(selecta_core ${SEL_CORE_KIND}
  core/version.c
  core/tag.c
  core/manifest_dump.c
  core/plugin_resolve.c
  core/codec.c
  core/machine.c
  core/config_dir.c
  protocol/parse.c
  host/host.c
  host/mem_class.c
  host/log.c
  engine/spsc.c
  engine/evtring.c
  engine/snapshot.c
  engine/engine.c
  engine/libsort.c
  engine/claims.c
  engine/sysfile_decl.c
  engine/queue.c
  engine/jam.c
  engine/history.c
  engine/shuffle.c
  engine/collorder.c
  engine/view.c
  engine/starcache.c
  uimodel/title.c
  uimodel/sitekey.c
  engine/prefs.c
  engine/options.c
  engine/format.c
  engine/voices.c
  engine/scheduler.c
  engine/viz.c
  engine/dsp_chain.c
  engine/timer.c)
target_include_directories(selecta_core PUBLIC ${PROJECT_SOURCE_DIR}/include)
# Loudness analyser (I187): double precision, desktop only. The Amiga build leaves it out and answers ANALYSE with an error.
if(SEL_AMIGA)
  target_compile_definitions(selecta_core PRIVATE SEL_NO_ANALYSE)
else()
  add_library(selecta_loudness STATIC analyse/loudness.c)
  target_include_directories(selecta_loudness PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/analyse)
  find_library(SEL_LIBM m)
  if(SEL_LIBM)
    target_link_libraries(selecta_loudness PUBLIC ${SEL_LIBM})
  endif()
  target_link_libraries(selecta_core PUBLIC selecta_loudness)
endif()

# Fixed-point mixer and resamplers (no float, no allocation).
# The SINC table is generated at build time by a host tool (float and libm
# live only there); the Amiga and Emscripten cross builds run the host compiler for it (I694a: the emcc output is a .wasm/.js
# pair that cannot run as a build step).
if(SEL_AMIGA OR EMSCRIPTEN)
  find_program(SEL_HOST_CC NAMES cc clang gcc REQUIRED)
else()
  set(SEL_HOST_CC "${CMAKE_C_COMPILER}")
endif()
set(SEL_GEN_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
add_custom_command(
  OUTPUT "${SEL_GEN_DIR}/sinc_table.h"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${SEL_GEN_DIR}"
  COMMAND "${SEL_HOST_CC}" -O1 -o "${SEL_GEN_DIR}/gen_sinc_table" "${PROJECT_SOURCE_DIR}/tools/gen_sinc_table.c" -lm
  COMMAND "${SEL_GEN_DIR}/gen_sinc_table" > "${SEL_GEN_DIR}/sinc_table.h"
  DEPENDS "${PROJECT_SOURCE_DIR}/tools/gen_sinc_table.c"
  VERBATIM)
add_custom_command(
  OUTPUT "${SEL_GEN_DIR}/viz_table.h"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${SEL_GEN_DIR}"
  COMMAND "${SEL_HOST_CC}" -O1 -o "${SEL_GEN_DIR}/gen_viz_table" "${PROJECT_SOURCE_DIR}/tools/gen_viz_table.c" -lm
  COMMAND "${SEL_GEN_DIR}/gen_viz_table" > "${SEL_GEN_DIR}/viz_table.h"
  DEPENDS "${PROJECT_SOURCE_DIR}/tools/gen_viz_table.c"
  VERBATIM)
add_custom_command(
  OUTPUT "${SEL_GEN_DIR}/pitch_table.h"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${SEL_GEN_DIR}"
  COMMAND "${SEL_HOST_CC}" -O1 -o "${SEL_GEN_DIR}/gen_pitch" "${PROJECT_SOURCE_DIR}/tools/gen_pitch.c" -lm
  COMMAND "${SEL_GEN_DIR}/gen_pitch" > "${SEL_GEN_DIR}/pitch_table.h"
  DEPENDS "${PROJECT_SOURCE_DIR}/tools/gen_pitch.c"
  VERBATIM)
add_custom_command(
  OUTPUT "${SEL_GEN_DIR}/dsp_coef.h"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${SEL_GEN_DIR}"
  COMMAND "${SEL_HOST_CC}" -O1 -o "${SEL_GEN_DIR}/gen_dsp_coef" "${PROJECT_SOURCE_DIR}/tools/gen_dsp_coef.c" -lm
  COMMAND "${SEL_GEN_DIR}/gen_dsp_coef" > "${SEL_GEN_DIR}/dsp_coef.h"
  DEPENDS "${PROJECT_SOURCE_DIR}/tools/gen_dsp_coef.c"
  VERBATIM)
add_custom_command(
  OUTPUT "${SEL_GEN_DIR}/xfade_table.h"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${SEL_GEN_DIR}"
  COMMAND "${SEL_HOST_CC}" -O1 -o "${SEL_GEN_DIR}/gen_xfade" "${PROJECT_SOURCE_DIR}/tools/gen_xfade.c" -lm
  COMMAND "${SEL_GEN_DIR}/gen_xfade" > "${SEL_GEN_DIR}/xfade_table.h"
  DEPENDS "${PROJECT_SOURCE_DIR}/tools/gen_xfade.c"
  VERBATIM)
target_sources(selecta_core PRIVATE "${SEL_GEN_DIR}/xfade_table.h" "${SEL_GEN_DIR}/viz_table.h" "${SEL_GEN_DIR}/pitch_table.h" "${SEL_GEN_DIR}/dsp_coef.h")
target_include_directories(selecta_core PRIVATE "${SEL_GEN_DIR}")
add_library(selecta_mixer STATIC mixer/mixer.c mixer/resample.c mixer/stage.c mixer/loudness_gain.c "${SEL_GEN_DIR}/sinc_table.h")
target_include_directories(selecta_mixer PUBLIC ${PROJECT_SOURCE_DIR}/include ${CMAKE_CURRENT_SOURCE_DIR}/mixer)
target_include_directories(selecta_mixer PRIVATE "${SEL_GEN_DIR}")
target_link_libraries(selecta_core PUBLIC selecta_mixer)
add_subdirectory(library)
target_link_libraries(selecta_core PUBLIC selecta_library)
add_subdirectory(uimodel)
add_subdirectory(gui)

# One clock source and one machine probe per platform. OS headers live only
# under src/core/<os>/ (RULES.md rule 3): C clock() plus sysctl (macOS) or
# /proc (Linux) on desktop, DateStamp and exec AttnFlags on Amiga.
target_include_directories(selecta_core PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/core ${CMAKE_CURRENT_SOURCE_DIR}/host)
if(SEL_AMIGA)
  target_sources(selecta_core PRIVATE core/amiga/clock.c core/amiga/machine.c core/amiga/config_mkdir.c core/amiga/dos_quiet.c core/amiga/pal.c
    core/amiga/loop.c core/amiga/mem.c core/amiga/stdio_latin1.c)
  # I218d: libnix path calls take UTF-8 (src/core/amiga/stdio_latin1.c). Every libc name wrapped there is listed here.
  target_link_options(selecta_core PUBLIC -Wl,--wrap=fopen -Wl,--wrap=open -Wl,--wrap=remove -Wl,--wrap=rename -Wl,--wrap=unlink
    -Wl,--wrap=mkdir -Wl,--wrap=rmdir -Wl,--wrap=stat -Wl,--wrap=access
    -Wl,--wrap=lstat -Wl,--wrap=utimes -Wl,--wrap=readlink -Wl,--wrap=getcwd)
  # The interrupt and audio-task path: integer only (T54 no-float-interrupt). The object list is generated from
  # the target, so the test counts what the build produced. Phase 3 adds the Paula sink (selecta_paula_irq in plugins); phase 4 adds paula14 (selecta_paula14_irq); the ahi output is rig-only.
  add_library(selecta_audio_irq OBJECT core/amiga/audio_int.c core/amiga/audio_task.c)
  target_include_directories(selecta_audio_irq PRIVATE ${PROJECT_SOURCE_DIR}/include)
  target_sources(selecta_core PRIVATE $<TARGET_OBJECTS:selecta_audio_irq>)
  file(GENERATE OUTPUT ${PROJECT_BINARY_DIR}/m2-interrupt-objects.txt
    CONTENT "$<JOIN:$<TARGET_OBJECTS:selecta_audio_irq>,\n>\n$<JOIN:$<TARGET_OBJECTS:selecta_paula_irq>,\n>\n$<JOIN:$<TARGET_OBJECTS:selecta_paula14_irq>,\n>\n")
  # T18 no-float-engine (cmake/no_float.cmake): the expected object set comes from the targets, not a hand
  # count. One line per checked target: name@source dir@binary dir@source prefix filter (regex)@sources (comma separated).
  # D-M3-3: SQLite (selecta_sqlite) and the R128 analyser are library-worker code where double is allowed;
  # they are excluded by target, simply by not being listed here. Everything listed must stay float-free.
  set(SEL_NOFLOAT_TARGETS selecta_core selecta_mixer sel_plugin_wav sel_plugin_null selecta_library selecta_formats selecta_shared_source selecta_shared_archive sel_plugin_sndh_source sel_plugin_asma sel_plugin_keygenmusic sel_plugin_aminet sel_plugin_hvsc)
  if(SELECTA_GPL_PLUGINS)
    list(APPEND SEL_NOFLOAT_TARGETS bbmp_ay_engine)  # I1223c: Beepola's engine only (the AY engines use Ayumi's doubles)
  endif()
  set(_nf "")
  foreach(_t IN LISTS SEL_NOFLOAT_TARGETS)
    if(_t STREQUAL "selecta_core")
      set(_filter "^(engine|protocol)/")
    elseif(_t STREQUAL "bbmp_ay_engine")
      set(_filter "beepola_engine\\.cpp")
    else()
      set(_filter "")
    endif()
    string(APPEND _nf "${_t}@$<TARGET_PROPERTY:${_t},SOURCE_DIR>@$<TARGET_PROPERTY:${_t},BINARY_DIR>@${_filter}@$<JOIN:$<TARGET_PROPERTY:${_t},SOURCES>,$<COMMA>>\n")
  endforeach()
  file(GENERATE OUTPUT ${PROJECT_BINARY_DIR}/no-float-targets.txt CONTENT "${_nf}")
elseif(APPLE)
  target_sources(selecta_core PRIVATE host/mem.c host/clock.c core/macos/machine.c core/macos/config_mkdir.c core/macos/pal.c)
else()
  target_sources(selecta_core PRIVATE host/mem.c host/clock.c core/linux/machine.c core/macos/config_mkdir.c core/macos/pal.c)
endif()
