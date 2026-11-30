# dui-source-page-names-first (MAC-YOUTUBE-LIST-FLASH): a source page paints its songs with their real names from the first frame.
# Johan 2026-11-30 (Mac): "if i click sources -> youtube it first shows incorrect data in the list and then it switches to proper names".
# Violated invariant: a page shows only its own final rows, never placeholder names. pls_reload_run filled pls_title from the keys
# (youtube:<id> tidied to the raw id) and the rows drew those until the posted song_briefs read landed with the titles; now the rows
# are placeholder bars (skel_rows) until that read lands. -DSELECTA -DSQLITE3 -DWORK -DSDL_BUILT
# Path: the live SDL loop, slow briefs read (SELECTA_LIB_BRIEFS_SLOW_MS=400), real clicks on the Sources chip and the YouTube row.
# Asserts, on the per-frame stderr line (row0 = the first painted song row's name):
# 1. no frame of the YouTube page paints a song row whose name is not a seeded title (no raw id, no other page's row);
# 2. a frame paints the seeded titles (the page really landed).
get_filename_component(HERE "${CMAKE_CURRENT_LIST_FILE}" DIRECTORY)
include("${HERE}/dui_run.cmake")
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}/cfg")
dui_require_sdl()
set(ENV{SDL_VIDEODRIVER} dummy)
set(ENV{SELECTA_NET_ALLOW} "127.0.0.1") # no YouTube traffic: the page lists the seeded library rows only
set(ENV{SELECTA_CACHE_DIR} "${WORK}/cache")
file(WRITE "${WORK}/cfg/prefs.conf" "library.sync_stale_days=0\n")
set(db "${WORK}/lib.db")
set(common --config-dir "${WORK}/cfg" --db "${db}" --ui desktop --view home --canvas 1280x2000 --clock fixed --stats) # every known source is listed under the Sources chip; YouTube is row 22 and sits under the player bar below 1600 px
dui_run(init ${common} --backend mem)
execute_process(COMMAND "${SQLITE3}" -cmd "PRAGMA trusted_schema=ON" "${db}"
  "INSERT INTO songs(key, source, path, name, artist, album, format, added) VALUES ('youtube:qqidAAAAAA1','youtube','youtube:qqidAAAAAA1','Chip Dream','Ana','','YouTube',500),('youtube:qqidBBBBBB2','youtube','youtube:qqidBBBBBB2','Night Drive','Ben','','YouTube',501),('youtube:qqidCCCCCC3','youtube','youtube:qqidCCCCCC3','Last Level','Cy','','YouTube',502)"
  RESULT_VARIABLE rc ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "seeding the youtube songs failed: ${err}")
endif()

file(WRITE "${WORK}/in.txt" "wait 300\n")
dui_run(c0 ${common} --backend mem --input "${WORK}/in.txt")
if(NOT "${c0}" MATCHES "sidechip 4 ([0-9]+) ([0-9]+) ([0-9]+) ([0-9]+)")
  message(FATAL_ERROR "no Sources chip (sidechip 4) in:\n${c0}")
endif()
math(EXPR sx "${CMAKE_MATCH_1} + ${CMAKE_MATCH_3} / 2")
math(EXPR sy "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4} / 2")
file(WRITE "${WORK}/in.txt" "wait 300\nclick ${sx} ${sy}\nwait 300\n")
dui_run(c1 ${common} --backend mem --input "${WORK}/in.txt")
if(NOT "${c1}" MATCHES "sidelib_row [0-9]+ ([0-9]+) ([0-9]+) ([0-9]+) ([0-9]+) pinned=[01] open=[01] kind=7 YouTube\n")
  message(FATAL_ERROR "no YouTube row under the Sources chip in:\n${c1}")
endif()
math(EXPR yx "${CMAKE_MATCH_1} + ${CMAKE_MATCH_3} / 2")
math(EXPR yy "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4} / 2")

set(ENV{SELECTA_SDL_TEST_LIVE} 1)
set(ENV{SELECTA_SOCKET} "/tmp/selecta-dui-source-page-names-first.sock")
set(ENV{SELECTA_LIB_BRIEFS_SLOW_MS} 400)
set(ENV{SELECTA_SDL_TEST_TIMED} "m${sx},${sy}@1500 d1,${sx},${sy}@1550 u1,${sx},${sy}@1600 m${yx},${yy}@2500 d1,${yx},${yy}@2550 u1,${yx},${yy}@2600 q@6000")
execute_process(COMMAND "${SELECTA}" ${common} --backend sdl
  OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "selecta exited ${rc}\nstdout:\n${o}\nstderr:\n${e}")
endif()
file(WRITE "${WORK}/frames.txt" "${e}")
string(REGEX MATCHALL "colkey=\\[youtube[^\n]* row0=\\[[^]\n]*\\]" frames "${e}")
set(named 0)
foreach(f IN LISTS frames)
  string(REGEX MATCH "row0=\\[([^]\n]*)\\]" _ "${f}")
  set(name "${CMAKE_MATCH_1}")
  if(name STREQUAL "")
    continue()
  endif()
  if(NOT name MATCHES "^(Chip Dream|Night Drive|Last Level)$")
    message(FATAL_ERROR "the YouTube page painted a song row named [${name}] before its titles (frames in ${WORK}/frames.txt):\n${f}")
  endif()
  math(EXPR named "${named} + 1")
endforeach()
if(named EQUAL 0)
  message(FATAL_ERROR "no frame of the YouTube page painted the seeded titles (${WORK}/frames.txt)")
endif()
message(STATUS "dui-source-page-names-first ok (${named} named frames, no placeholder name)")
