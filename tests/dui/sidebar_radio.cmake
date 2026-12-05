# dui-sidebar-radio (RADIO-CHIP-D4F7, FILTER-ALL-D4F7): the Radio chip, the last Your Library chip, lists the radio lists (the Radios
# and Streams playlists, the Radio Browser source) as playlist and source rows (shared uimodel chip tables, mask bit SEL_LIB_ITEM_RADIO);
# a click on the Radios row opens its playlist page, and that page carries the I1235 filter field, which narrows the station rows.
# I1558: the Radios and Streams lists are Radio chip rows only; All and Playlists leave them out (Johan read them as one-row categories).
#   -DSELECTA -DSONGS -DWORK
get_filename_component(HERE "${CMAKE_CURRENT_LIST_FILE}" DIRECTORY)
include("${HERE}/dui_run.cmake")
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
find_program(SQLITE3 sqlite3)
if(NOT SQLITE3)
  message(FATAL_ERROR "dui-sidebar-radio needs the sqlite3 command line tool to load the fixture library")
endif()
set(db "${WORK}/lib.db")
dui_run(init --ui desktop --backend mem --view home --canvas 1280x1400 --clock fixed --stats --db "${db}")
execute_process(COMMAND "${SQLITE3}" -cmd "PRAGMA trusted_schema=ON" "${db}" INPUT_FILE "${HERE}/fixture_library.sql"
  RESULT_VARIABLE rc ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "loading the fixture failed: ${err}")
endif()
# The Radios list with two stations (the engine seeds Radios with Modules.pl Radio at attach, I1554; this makes the rows fixed).
execute_process(COMMAND "${SQLITE3}" "${db}"
  "DELETE FROM playlist_entries WHERE playlist_id IN (SELECT id FROM playlists WHERE name='Radios'); DELETE FROM playlists WHERE name='Radios';\
 INSERT INTO playlists(name) VALUES('Radios');\
 INSERT INTO playlist_entries(playlist_id,pos,key) SELECT id,0,'http://radio.modules.pl:8500/listen.pls' FROM playlists WHERE name='Radios';\
 INSERT INTO playlist_entries(playlist_id,pos,key) SELECT id,1,'http://example.invalid/other.pls' FROM playlists WHERE name='Radios';"
  RESULT_VARIABLE rc ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "seeding the Radios list failed: ${err}")
endif()

function(expect_eq what got want)
  if(NOT "${got}" STREQUAL "${want}")
    message(FATAL_ERROR "${what}: got '${got}', expected '${want}'")
  endif()
endfunction()
function(items_of out dump)
  if(NOT "${dump}" MATCHES "sidelib draws=[0-9]+ rows=[0-9]+ items=([0-9]+) ")
    message(FATAL_ERROR "no sidelib line in:\n${dump}")
  endif()
  set(${out} "${CMAKE_MATCH_1}" PARENT_SCOPE)
endfunction()

set(common --ui desktop --backend mem --view home --clock fixed --stats --db "${db}" --canvas 1280x1400)
file(WRITE "${WORK}/idle.txt" "wait 100\n")
dui_run(c0 ${common} --input "${WORK}/idle.txt")
# Radio is chip 6 (the seventh, after Formats).
if(NOT "${c0}" MATCHES "sidechip 6 (-?[0-9]+) (-?[0-9]+) ([0-9]+) ([0-9]+) sel=0")
  message(FATAL_ERROR "no Radio chip (sidechip 6) in:\n${c0}")
endif()
math(EXPR fx "${CMAKE_MATCH_1} + ${CMAKE_MATCH_3} / 2")
math(EXPR fy "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4} / 2")
string(REGEX MATCHALL "kind=3 Radios\n" all_radios "${c0}")
list(LENGTH all_radios n_all_radios)
expect_eq("Radios rows under All (I1558: none, the Radio chip holds them)" "${n_all_radios}" "0")

# 1. The Radio chip: the Radios row, the chip in force, the page still Home, no album or artist rows.
file(WRITE "${WORK}/chip.txt" "click ${fx} ${fy}\nwait 100\n")
dui_run(c1 ${common} --input "${WORK}/chip.txt")
if(NOT "${c1}" MATCHES "sidechips chip=7 ")
  message(FATAL_ERROR "the Radio chip is not in force in:\n${c1}")
endif()
if(NOT "${c1}" MATCHES "nav page=home")
  message(FATAL_ERROR "the Radio chip left the Home page in:\n${c1}")
endif()
if("${c1}" MATCHES "sidelib_row [^\n]* kind=[0124568] ")
  message(FATAL_ERROR "the Radio chip lists rows that are no radio list in:\n${c1}")
endif()
if(NOT "${c1}" MATCHES "sidelib_row [0-9]+ (-?[0-9]+) (-?[0-9]+) ([0-9]+) ([0-9]+) pinned=0 open=[01] kind=3 Radios\n")
  message(FATAL_ERROR "no Radios row under the Radio chip in:\n${c1}")
endif()
math(EXPR rx "${CMAKE_MATCH_1} + ${CMAKE_MATCH_3} / 2")
math(EXPR ry "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4} / 2")

# 2. The Radios row opens its playlist page, which carries the filter field.
set(open "click ${fx} ${fy}\nwait 100\nclick ${rx} ${ry}\nwait 100\n")
file(WRITE "${WORK}/open.txt" "${open}")
dui_run(c2 ${common} --input "${WORK}/open.txt")
if(NOT "${c2}" MATCHES "page=collection")
  message(FATAL_ERROR "the Radios row did not open the collection page in:\n${c2}")
endif()
if(NOT "${c2}" MATCHES "collection_tools shown=1 field=1")
  message(FATAL_ERROR "FILTER-ALL: the Radios page has no filter field in:\n${c2}")
endif()
if(NOT "${c2}" MATCHES "collection kind=[^\n]* find=(-?[0-9]+),(-?[0-9]+),([0-9]+),([0-9]+) ")
  message(FATAL_ERROR "no find rectangle in:\n${c2}")
endif()
math(EXPR qx "${CMAKE_MATCH_1} + ${CMAKE_MATCH_3} / 2")
math(EXPR qy "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4} / 2")

# 3. Typing into the field narrows the two stations to the Modules.pl one.
file(WRITE "${WORK}/find.txt" "${open}click ${qx} ${qy}\nwait 100\nkey m\nkey o\nkey d\nkey u\nkey l\nkey e\nwait 100\n")
dui_run(c3 ${common} --input "${WORK}/find.txt")
if(NOT "${c3}" MATCHES "collection kind=[^\n]* q=\\[module\\] shown=([0-9]+) of=([0-9]+) ")
  message(FATAL_ERROR "the filter text did not reach the Radios page in:\n${c3}")
endif()
expect_eq("Radios stations matching module" "${CMAKE_MATCH_1}" "1")
expect_eq("Radios stations in the list" "${CMAKE_MATCH_2}" "2")
