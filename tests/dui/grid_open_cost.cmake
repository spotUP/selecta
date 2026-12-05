# dui-grid-open-cost (8c4f): opening the Library Grid on a large library stays inside the 200 ms navigation budget. -DSELECTA -DWORK -DSDL_BUILT
# Report (2026-12-05, b33): on a copy of a real library (tens of thousands of songs) the Grid segment of the Library style chooser burnt
# about 2.5 minutes of CPU before the grid showed; Cover Flow afterwards was quick. The Grid click sends LIBRARY_SEARCH "", VIEW_SOURCE
# query, VIEW_WINDOW 12 and VIEW_STYLE grid (lib_style_click / lib_grid_source in desktop_ui.c).
# This test drives the real SDL loop (pattern of dui-nav-turn-cost) on a 50000 song library with 5000 albums: the Library page, then one
# click on the Grid segment, whose rectangle is read from the idle stats dump ("style_chooser 0 Grid x y w h").
# Per run: turn_ms_max < 200 and pump_ms_max < 200 (best of 3, a loaded machine can push one run over). Sentinels: the grid really drew
# and the Grid segment is selected, so a missed click cannot pass.
get_filename_component(HERE "${CMAKE_CURRENT_LIST_FILE}" DIRECTORY)
include("${HERE}/dui_run.cmake")
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
dui_require_sdl()
set(ENV{SDL_VIDEODRIVER} dummy)
find_program(SQLITE3 sqlite3)
if(NOT SQLITE3)
  message(FATAL_ERROR "dui-grid-open-cost needs the sqlite3 command line tool to seed the library")
endif()
set(db "${WORK}/lib.db")
dui_run(init --ui desktop --backend mem --view home --canvas 1440x800 --clock fixed --stats --db "${db}")
string(CONCAT seed
  "DROP TRIGGER IF EXISTS songs_ai; DROP TRIGGER IF EXISTS songs_album_ai; DROP TRIGGER IF EXISTS songs_album_au; "
  "WITH RECURSIVE n(i) AS (SELECT 1 UNION ALL SELECT i + 1 FROM n WHERE i < 50000) "
  "INSERT INTO songs(key, source, path, name, artist, album, format, added) "
  "SELECT 'modland:' || i, 'modland', '/m/' || i || '.mod', 'Song ' || i, 'Artist ' || (i % 2000), 'Album ' || (i % 5000), "
  "CASE i % 3 WHEN 0 THEN 'Protracker' WHEN 1 THEN 'Fasttracker 2' ELSE 'Impulsetracker' END, 1 FROM n; "
  "INSERT INTO albums(name, artist) SELECT DISTINCT album, artist FROM songs;")
execute_process(COMMAND "${SQLITE3}" -cmd "PRAGMA trusted_schema=ON" "${db}" "${seed}" RESULT_VARIABLE rc ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "seeding the large library failed: ${err}")
endif()
file(COPY_FILE "${db}" "${WORK}/base.db")

dui_run(idle --ui desktop --backend mem --view library --clock fixed --stats --db "${db}" --canvas 1440x800)
if(NOT "${idle}" MATCHES "style_chooser 0 Grid (-?[0-9]+) (-?[0-9]+) (-?[0-9]+) (-?[0-9]+) ")
  message(FATAL_ERROR "no style_chooser 0 Grid line in:\n${idle}")
endif()
math(EXPR gx "${CMAKE_MATCH_1} + ${CMAKE_MATCH_3} / 2")
math(EXPR gy "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4} / 2")

set(best_turn 999999)
set(best_pump 999999)
foreach(attempt RANGE 1 3)
  file(COPY_FILE "${WORK}/base.db" "${db}")
  file(REMOVE_RECURSE "${WORK}/cfg")
  file(MAKE_DIRECTORY "${WORK}/cfg")
  file(WRITE "${WORK}/cfg/prefs.conf" "library.sync_stale_days=0\n")
  set(ENV{SELECTA_SDL_TEST_LIVE} 1)
  set(ENV{SELECTA_SOCKET} "/tmp/selecta-dui-grid-open-cost.sock")
  set(ENV{SELECTA_SDL_TEST_TIMED} "m${gx},${gy}@4000 d1,${gx},${gy}@4050 u1,${gx},${gy}@4100 q@9000")
  execute_process(COMMAND "${SELECTA}" --config-dir "${WORK}/cfg" --db "${db}" --ui desktop --backend sdl --view library --canvas 1440x800
    --clock fixed --stats OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "selecta exited ${rc}\nstdout:\n${o}\nstderr:\n${e}")
  endif()
  if(NOT "${o}" MATCHES "turn_ms_max=([0-9]+)")
    message(FATAL_ERROR "no turn_ms_max in:\n${o}")
  endif()
  set(turn ${CMAKE_MATCH_1})
  if(NOT "${o}" MATCHES "ui_stats_pump id=desktop pump_ms_max=([0-9]+)")
    message(FATAL_ERROR "no ui_stats_pump line in:\n${o}")
  endif()
  set(pump ${CMAKE_MATCH_1})
  if(NOT "${o}" MATCHES "grid draws [1-9][0-9]* " OR NOT "${o}" MATCHES "style_chooser 0 Grid [-0-9]+ [-0-9]+ [-0-9]+ [-0-9]+ selected=1")
    message(FATAL_ERROR "the Grid never opened:\n${o}")
  endif()
  if(turn LESS best_turn)
    set(best_turn ${turn})
  endif()
  if(pump LESS best_pump)
    set(best_pump ${pump})
  endif()
  if(best_turn LESS 200 AND best_pump LESS 200)
    break()
  endif()
endforeach()
if(NOT best_turn LESS 200 OR NOT best_pump LESS 200)
  message(FATAL_ERROR "opening the Grid: best of 3 runs turn_ms_max=${best_turn} pump_ms_max=${best_pump}, want both < 200")
endif()
message(STATUS "dui-grid-open-cost ok (turn_ms_max=${best_turn} pump_ms_max=${best_pump})")
