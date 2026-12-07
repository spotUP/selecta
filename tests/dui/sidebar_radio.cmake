# dui-sidebar-radio (RADIO-CHIP-D4F7, FILTER-ALL-D4F7, RADIO-CHIP-8C4F): the Radio chip, the last Your Library chip, lists one row, the
# Radio Browser source (mask bit SEL_LIB_ITEM_RADIO, shared uimodel chip tables). The Radios playlist is no row anywhere; the user's Streams list is a plain playlist
# (Johan 2026-12-07: "we only need the radio browser with modules.pl radio added to it"); Modules.pl Radio is a station inside Radio
# Browser (engine drill_radio_rows). A click on the row opens the Radio Browser source page.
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
# A Radios and a Streams list as an older Selecta left them (I1554 seed, STREAM_ADD); neither may show as a Radio chip row; Streams lists as a playlist.
execute_process(COMMAND "${SQLITE3}" "${db}"
  "DELETE FROM playlist_entries WHERE playlist_id IN (SELECT id FROM playlists WHERE name IN ('Radios','Streams'));\
 DELETE FROM playlists WHERE name IN ('Radios','Streams'); INSERT INTO playlists(name) VALUES('Radios'); INSERT INTO playlists(name) VALUES('Streams');\
 INSERT INTO playlist_entries(playlist_id,pos,key) SELECT id,0,'http://radio.modules.pl:8500/listen.pls' FROM playlists WHERE name IN ('Radios','Streams');\
 INSERT INTO playlist_entries(playlist_id,pos,key) SELECT id,1,'http://user.example.invalid/live.pls' FROM playlists WHERE name='Streams';"
  RESULT_VARIABLE rc ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "seeding the Radios and Streams lists failed: ${err}")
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
# STREAMS-PLAYLIST-8C4F (Johan 2026-12-07 "Under Playlists chip"): the user's Streams list is a playlist row.
string(REGEX MATCHALL "kind=3 Streams\n" all_streams "${c0}")
list(LENGTH all_streams n_all_streams)
expect_eq("Streams playlist rows under All" "${n_all_streams}" "1")

# 1. The Radio chip: one row, Radio Browser; the chip in force, the page still Home, no playlist, album or artist rows.
file(WRITE "${WORK}/chip.txt" "click ${fx} ${fy}\nwait 100\n")
dui_run(c1 ${common} --input "${WORK}/chip.txt")
if(NOT "${c1}" MATCHES "sidechips chip=7 ")
  message(FATAL_ERROR "the Radio chip is not in force in:\n${c1}")
endif()
if(NOT "${c1}" MATCHES "nav page=home")
  message(FATAL_ERROR "the Radio chip left the Home page in:\n${c1}")
endif()
if("${c1}" MATCHES "sidelib_row [^\n]* kind=[0-68] ")
  message(FATAL_ERROR "the Radio chip lists rows that are not the Radio Browser source in:\n${c1}")
endif()
string(REGEX MATCHALL "sidelib_row [^\n]* kind=7 [^\n]*\n" radio_rows "${c1}")
list(LENGTH radio_rows n_radio_rows)
expect_eq("Radio chip rows (one: Radio Browser)" "${n_radio_rows}" "1")
if(NOT "${c1}" MATCHES "sidelib_row [0-9]+ (-?[0-9]+) (-?[0-9]+) ([0-9]+) ([0-9]+) pinned=0 open=[01] kind=7 Radio Browser\n")
  message(FATAL_ERROR "no Radio Browser row under the Radio chip in:\n${c1}")
endif()
math(EXPR rx "${CMAKE_MATCH_1} + ${CMAKE_MATCH_3} / 2")
math(EXPR ry "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4} / 2")

# 2. The Radio Browser row opens its source page (the drill page, whose root holds the Radio group with Modules.pl Radio).
file(WRITE "${WORK}/open.txt" "click ${fx} ${fy}\nwait 100\nclick ${rx} ${ry}\nwait 100\n")
dui_run(c2 ${common} --input "${WORK}/open.txt")
if(NOT "${c2}" MATCHES "page=collection")
  message(FATAL_ERROR "the Radio Browser row did not open the collection page in:\n${c2}")
endif()
if(NOT "${c2}" MATCHES "drill page=")
  message(FATAL_ERROR "the Radio Browser page is no source drill page in:\n${c2}")
endif()

# 3. RADIO-STREAMS-8C4F (Johan 2026-12-07): the user's own streams (the Streams list) lead the Radio group of Radio Browser, a
# station already in the table (Modules.pl) shows once, and a stream row opens the shared song menu (Add to Playlist).
if(NOT "${c2}" MATCHES "\ndrill [^\n]* rows=([0-9]+) [^\n]* row0=(-?[0-9]+),(-?[0-9]+),([0-9]+),([0-9]+) row1=-?[0-9]+,(-?[0-9]+),")
  message(FATAL_ERROR "no drill root geometry in:\n${c2}")
endif()
# The Radio group is the last root row (drill_build appends it after the catalogue groups; drl_filter keeps the order).
math(EXPR gx "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4} / 2")
math(EXPR gy "${CMAKE_MATCH_3} + ${CMAKE_MATCH_5} / 2 + (${CMAKE_MATCH_1} - 1) * (${CMAKE_MATCH_6} - ${CMAKE_MATCH_3})")
set(to_radio "click ${fx} ${fy}\nwait 100\nclick ${rx} ${ry}\nwait 100\nclick ${gx} ${gy}\nwait 100\n")
file(WRITE "${WORK}/radio.txt" "${to_radio}")
dui_run(c3 ${common} --input "${WORK}/radio.txt")
if(NOT "${c3}" MATCHES "\ndrill [^\n]* path=\\[radio[^\n]* pager=([0-9]+) song0=\\[([^]\n]*)\\]")
  message(FATAL_ERROR "the Radio group did not open a station list in:\n${c3}")
endif()
expect_eq("Radio group rows (the user stream and Modules.pl, once each)" "${CMAKE_MATCH_1}" "2")
expect_eq("first Radio group row (the user's own stream)" "${CMAKE_MATCH_2}" "http://user.example.invalid/live.pls")
if(NOT "${c3}" MATCHES "\ndrill [^\n]* row0=(-?[0-9]+),(-?[0-9]+),([0-9]+),([0-9]+)")
  message(FATAL_ERROR "no station row geometry in:\n${c3}")
endif()
math(EXPR sx "${CMAKE_MATCH_1} + ${CMAKE_MATCH_3} / 2")
math(EXPR sy "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4} / 2")
file(WRITE "${WORK}/menu.txt" "${to_radio}move ${sx} ${sy}\nrclick ${sx} ${sy}\nwait 1\n")
dui_run(c4 ${common} --input "${WORK}/menu.txt")
if(NOT "${c4}" MATCHES "song_menu open=1 items=[0-9]+ opens=1")
  message(FATAL_ERROR "a right click on a stream row did not open the song menu (Add to Playlist) in:\n${c4}")
endif()
message(STATUS "dui_sidebar_radio_streams_ok")
