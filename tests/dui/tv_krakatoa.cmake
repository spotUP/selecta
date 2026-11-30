# viz-krakatoa-tv (8c4f, design thoughts/shared/designs/2026-11-25-i1522-tv-ui.md 5.2 and 8, row T8). -DSELECTA -DWORK
# -DKRK_BUILT. Johan (Mac): "there is no krakatoa visualizer in tv mode". Violated invariant: the TV Visualizer scene
# must reach every plugin effect, Krakatoa (Smoke) included. TV mode owns the keyboard (1-6 scenes, G, Escape), so the
# Visualizer scene only showed the effect picked before TV mode was entered; nothing in TV mode reached Krakatoa.
# Now V steps the plugin effects (through PREF_SET ui.desktop.viz, the menu's path) and shows the Visualizer scene.
# The run starts on Sid Registers (the effect before Krakatoa), turns TV mode on with Command-0, presses V once and
# reads the --stats dump: still TV mode on the Visualizer scene, the drawing plugin is viz_krakatoa, and the plugin's
# own sentinel says its GPU step ran (steps > 0, gpu 1), so the TV scene drew Krakatoa through viz_draw_area_bg.
if(NOT KRK_BUILT)
  message(STATUS "SELECTA_SKIP: viz_krakatoa not built (needs APPLE, -DSELECTA_UI_DESKTOP=ON, glslangValidator and spirv-cross)")
  return()
endif()
get_filename_component(HERE "${CMAKE_CURRENT_LIST_FILE}" DIRECTORY)
include("${HERE}/dui_run.cmake")
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}/cfg")
file(WRITE "${WORK}/cfg/prefs.conf" "library.sync_stale_days=0\nui.desktop.viz=viz_sidregs\n")
file(WRITE "${WORK}/in.txt" "wait 100\nkey ctrl+0\nwait 20\nkey v\nwait 20\n")
dui_run(o --db "${WORK}/k.db" --ui desktop --backend mem --view home --canvas 1280x800 --clock fixed --stats
  --exec "OPEN ${HERE}/../m3/lyrics/ambient.mod" --ticks 12 --input "${WORK}/in.txt")

if(NOT "${o}" MATCHES "tv mode=1 scene=1 visual=1")
  message(FATAL_ERROR "want TV mode on the Visualizer scene (tv mode=1 scene=1 visual=1) in:\n${o}")
endif()
if(NOT "${o}" MATCHES "viz frames [0-9]+ song_ms [0-9]+ plugin ([a-z_]+) plugins ([0-9]+)")
  message(FATAL_ERROR "no viz sentinel in:\n${o}")
endif()
if(NOT CMAKE_MATCH_1 STREQUAL "viz_krakatoa")
  message(FATAL_ERROR "V in TV mode from viz_sidregs left plugin ${CMAKE_MATCH_1}, want viz_krakatoa")
endif()
if(NOT "${o}" MATCHES "viz_stats viz_krakatoa krakatoa grid [0-9x]+ jacobi [0-9]+ steps ([0-9]+) .* gpu ([01])")
  message(FATAL_ERROR "no viz_stats line for viz_krakatoa in:\n${o}")
endif()
if(NOT CMAKE_MATCH_1 GREATER 0 OR NOT CMAKE_MATCH_2 EQUAL 1)
  message(FATAL_ERROR "Krakatoa did not draw in the TV scene: steps ${CMAKE_MATCH_1} gpu ${CMAKE_MATCH_2}")
endif()
message(STATUS "viz-krakatoa-tv: TV Visualizer scene drew Krakatoa, steps ${CMAKE_MATCH_1} gpu 1")
