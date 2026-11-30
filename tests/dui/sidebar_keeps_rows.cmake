# dui-sidebar-keeps-rows (MAC-SIDEBAR-FLASH): a failed library read never empties the sidebar list.
#   -DSELECTA -DSONGS -DWORK
# Before the fix a failed grown re-read (the second read, at the full row count) came back as 0 rows, so Albums, Playlists and
# Browse Folders showed for a moment and then went away. Now the failed read keeps the rows, logs one
# `library_items_read_failed rc` line and re-reads (at most SIDE_LIB_RETRIES times).
# Seed: 150 albums and 120 playlists (more than the first read's 64-row cap, so the sidebar re-reads), as dui-sidebar-counts.
# SELECTA_LIB_ITEMS_FAIL_NTH=2 makes the second library items read fail with SQLITE_BUSY.
get_filename_component(HERE "${CMAKE_CURRENT_LIST_FILE}" DIRECTORY)
include("${HERE}/dui_run.cmake")
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
find_program(SQLITE3 sqlite3)
if(NOT SQLITE3)
  message(FATAL_ERROR "dui-sidebar-keeps-rows needs the sqlite3 command line tool to seed the library")
endif()
set(db "${WORK}/lib.db")
dui_run(init --ui desktop --backend mem --view home --canvas 1280x800 --clock fixed --stats --db "${db}")
set(sql "BEGIN;\n")
foreach(i RANGE 1 150)
  string(APPEND sql "INSERT INTO albums(name, artist) VALUES('Album ${i}','Artist ${i}');\n")
endforeach()
foreach(i RANGE 1 120)
  string(APPEND sql "INSERT INTO playlists(name) VALUES('Playlist ${i}');\n")
endforeach()
string(APPEND sql "COMMIT;\n")
file(WRITE "${WORK}/seed.sql" "${sql}")
execute_process(COMMAND "${SQLITE3}" -cmd "PRAGMA trusted_schema=ON" "${db}" INPUT_FILE "${WORK}/seed.sql"
  RESULT_VARIABLE rc ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "seeding the library failed: ${err}")
endif()
file(WRITE "${WORK}/idle.txt" "wait 100\n")

set(ENV{SELECTA_LIB_ITEMS_FAIL_NTH} 2)
dui_run(s1 --ui desktop --backend mem --view home --clock fixed --stats --db "${db}" --canvas 1280x1400 --input "${WORK}/idle.txt")
unset(ENV{SELECTA_LIB_ITEMS_FAIL_NTH})
# The engine log line goes only to --log; the sidebar's own failure counter proves the failed read reached it.
if(NOT "${s1}" MATCHES "sidelib_fails n=[0-9]+ total=[1-9]")
  message(FATAL_ERROR "the failing read never reached the sidebar (no sidelib_fails total>=1):\n${s1}")
endif()
if(NOT "${s1}" MATCHES "sidelib draws=[0-9]+ rows=[0-9]+ items=([0-9]+)")
  message(FATAL_ERROR "no sidelib line in:\n${s1}")
endif()
if(CMAKE_MATCH_1 LESS 270)
  message(FATAL_ERROR "after a failed read the sidebar list holds ${CMAKE_MATCH_1} items, expected at least 270")
endif()
