# dui-sidebar-counts (MAC-SIDEBAR-ALBUMS-MISSING, MAC-SIDEBAR-PLAYLISTS-MISSING): the sidebar Your Library list holds every
# album and playlist, and the Playlists page lists every playlist, however many the library holds.
#   -DSELECTA -DSONGS -DWORK
# Before the fix the sidebar list stopped at 64 rows (SIDE_LIB_MAX, a fixed array) and the Playlists page at the playlists whose
# folder-tree lines fit in 4096 bytes (SEL_RD_FOLDERS_MAX), about 70 long names.
# Seed: 150 albums and 120 playlists with 50-character names, loaded with sqlite3 after an init run.
# 1. The sidebar dump `sidelib ... items=<n>` lists at least 270 items (150 albums + 120 playlists, plus pinned rows and sources).
# 2. The Playlists page dump `pl draws ... count <n>` lists at least 120 playlists.
get_filename_component(HERE "${CMAKE_CURRENT_LIST_FILE}" DIRECTORY)
include("${HERE}/dui_run.cmake")
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
find_program(SQLITE3 sqlite3)
if(NOT SQLITE3)
  message(FATAL_ERROR "dui-sidebar-counts needs the sqlite3 command line tool to seed the library")
endif()
set(db "${WORK}/lib.db")
dui_run(init --ui desktop --backend mem --view home --canvas 1280x800 --clock fixed --stats --db "${db}")
set(sql "BEGIN;\n")
foreach(i RANGE 1 150)
  string(APPEND sql "INSERT INTO albums(name, artist) VALUES('Album ${i}','Artist ${i}');\n")
endforeach()
foreach(i RANGE 1 120)
  string(APPEND sql "INSERT INTO playlists(name) VALUES('A long playlist name that fills fifty bytes ${i}');\n")
endforeach()
string(APPEND sql "COMMIT;\n")
file(WRITE "${WORK}/seed.sql" "${sql}")
execute_process(COMMAND "${SQLITE3}" -cmd "PRAGMA trusted_schema=ON" "${db}" INPUT_FILE "${WORK}/seed.sql"
  RESULT_VARIABLE rc ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "seeding the library failed: ${err}")
endif()
file(WRITE "${WORK}/idle.txt" "wait 100\n")

dui_run(s1 --ui desktop --backend mem --view home --clock fixed --stats --db "${db}" --canvas 1280x1400 --input "${WORK}/idle.txt")
if(NOT "${s1}" MATCHES "sidelib draws=[0-9]+ rows=[0-9]+ items=([0-9]+)")
  message(FATAL_ERROR "no sidelib line in:\n${s1}")
endif()
if(CMAKE_MATCH_1 LESS 270)
  message(FATAL_ERROR "the sidebar list holds ${CMAKE_MATCH_1} items, expected at least 270 (150 albums + 120 playlists)")
endif()

dui_run(p1 --ui desktop --backend mem --view playlists --clock fixed --stats --db "${db}" --canvas 1280x1400 --input "${WORK}/idle.txt")
if(NOT "${p1}" MATCHES "pl draws [0-9]+ rows [0-9]+ cmds [0-9]+ opens [0-9]+ count ([0-9]+)")
  message(FATAL_ERROR "no playlists page line in:\n${p1}")
endif()
if(CMAKE_MATCH_1 LESS 120)
  message(FATAL_ERROR "the Playlists page lists ${CMAKE_MATCH_1} playlists, expected at least 120")
endif()
