# dui-source-drill-enter (MAC-ARTIST-ENTER, Johan 2026-11-29: "artists are listed enter doesnt play songs"): the keyboard walks a source
# page's drill the way the pointer does. Down moves the focus over the drill rows, Enter on a group row opens it (as a click does, I790),
# and Enter on a song row of the last level plays it (as a double click does, I1540). Before the fix col_list_key only knew song rows, so
# on the root and artist levels Down and Enter did nothing. -DSELECTA -DWORK -DSONGS
# Seed: source "hvsc" with three songs by two artists; the files are real (copies of the test module), so Enter really opens one.
# 1. Down x2 + Enter on the root level (Categories, Artists, New, Letters: one platform, no Platforms row) opens the Artists level (page 2, two rows).
# 2. Down + Enter on the first artist opens its songs (page 3, two song rows).
# 3. Down + Enter on the first song plays it: the `list_focus` line counts one play and names the song file.
get_filename_component(HERE "${CMAKE_CURRENT_LIST_FILE}" DIRECTORY)
include("${HERE}/dui_run.cmake")
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}/h")
find_program(SQLITE3 sqlite3)
if(NOT SQLITE3)
  message(FATAL_ERROR "dui-source-drill-enter needs the sqlite3 command line tool to seed the library")
endif()
set(db "${WORK}/lib.db")
set(canvas 1280x1600)
set(common --ui desktop --backend mem --view home --clock fixed --stats --db "${db}")
dui_run(init ${common} --canvas ${canvas})
set(seed "DROP TRIGGER IF EXISTS songs_ai; ")
foreach(spec "1:Artist A" "2:Artist A" "3:Artist B")
  string(REPLACE ":" ";" pair "${spec}")
  list(GET pair 0 n)
  list(GET pair 1 who)
  file(COPY_FILE "${SONGS}/selecta-test.mod" "${WORK}/h/s${n}.mod")
  string(APPEND seed "INSERT INTO songs(key, source, path, name, artist, album, format, added) "
    "VALUES('hvsc:${n}', 'hvsc', '${WORK}/h/s${n}.mod', 'Song ${n}', '${who}', '', 'Protracker', 1); ")
endforeach()
execute_process(COMMAND "${SQLITE3}" -cmd "PRAGMA trusted_schema=ON" "${db}" "${seed}" RESULT_VARIABLE rc ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "seeding the drill source failed: ${err}")
endif()
# Opening a source touches Recents and reorders the sidebar, so every run starts from the seeded database.
file(COPY_FILE "${db}" "${WORK}/base.db")
function(run out input)
  file(COPY_FILE "${WORK}/base.db" "${db}")
  file(WRITE "${WORK}/in.txt" "${input}")
  dui_run(o ${common} --canvas ${canvas} --input "${WORK}/in.txt")
  set(${out} "${o}" PARENT_SCOPE)
endfunction()
function(drill_field out dump field)
  if(NOT "${dump}" MATCHES "\ndrill ([^\n]* )?${field}=([^ \n]*)")
    message(FATAL_ERROR "no drill line with ${field} in:\n${dump}")
  endif()
  set(${out} "${CMAKE_MATCH_2}" PARENT_SCOPE)
endfunction()

# The Sources chip (index 3) narrows Your Library to the source rows, then a click on HVSC opens its root drill level (as dui-source-drill).
# The sidebar chips and rows sit at other heights at other canvas widths, so the click path is measured per ${canvas}.
function(root_path out)
  run(idle "wait 100\n")
  if(NOT "${idle}" MATCHES "sidechip 3 ([0-9]+) ([0-9]+) ([0-9]+) ([0-9]+)")
    message(FATAL_ERROR "no sidechip 3 in:\n${idle}")
  endif()
  math(EXPR rx "${CMAKE_MATCH_1} + ${CMAKE_MATCH_3} / 2")
  math(EXPR ry "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4} / 2")
  set(chip "click ${rx} ${ry}\nwait 300\n")
  run(chipped "${chip}")
  if(NOT "${chipped}" MATCHES "sidelib_row [0-9]+ ([0-9]+) ([0-9]+) ([0-9]+) ([0-9]+) pinned=[01] open=[01] kind=7 HVSC\n")
    message(FATAL_ERROR "no sidebar row of kind 7 'HVSC' in:\n${chipped}")
  endif()
  math(EXPR sx "${CMAKE_MATCH_1} + ${CMAKE_MATCH_3} / 2")
  math(EXPR sy "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4} / 2")
  set(${out} "${chip}click ${sx} ${sy}\nwait 100\n" PARENT_SCOPE)
endfunction()
root_path(root)

# 1. The Artists row of the root level, by keyboard.
# drill_field stops at a space, so the label "[Artist A]" reads "[Artist".
set(arts "${root}key down\nkey down\nkey enter\nwait 100\n")
run(a "${arts}")
drill_field(pg "${a}" page)
drill_field(rows "${a}" rows)
drill_field(first "${a}" first)
if(NOT pg EQUAL 2 OR NOT rows EQUAL 2 OR NOT "${first}" STREQUAL "[Artist")
  message(FATAL_ERROR "Enter on the Artists root row must open the artist list (page 2, 2 rows, first [Artist A]), got page=${pg} rows=${rows} first=${first}:\n${a}")
endif()

# 2. Enter on the first artist opens its songs.
set(songs "${arts}key down\nkey enter\nwait 100\n")
run(s "${songs}")
drill_field(pg "${s}" page)
if(NOT pg EQUAL 3 OR NOT "${s}" MATCHES "collection kind=source [^\n]* shown=2 of=2")
  message(FATAL_ERROR "Enter on an artist row must open its two songs (page 3), got page=${pg}:\n${s}")
endif()

# 3. Enter on the first song plays it. plays 1 is the play request; song= stays - while
# the source fetch of the fixture song is still running.
run(p "${songs}key down\nkey enter\nwait 500\n")
if(NOT "${p}" MATCHES "list_focus page [0-9]+ row 0 activates [0-9]+ plays 1 song=(s[12]\\.mod|-)\n")
  message(FATAL_ERROR "Enter on the first song row of the artist must play it (row 0, plays 1, song s1/s2):\n${p}")
endif()
# 4. MAC-RATING-LIST-OVERLAP (Johan 2026-11-30: "the ratings in the list are covered by the other controls"): the hover icons and
# "..." of a song row take the row's right end; no rating mark may sit under them, at the normal, a narrow and a wide window.
function(check_no_cover dump label)
  string(REGEX MATCHALL "\nrateacts [0-9]+ [-0-9]+ [0-9]+ overlap=[01]" lines "${dump}")
  list(LENGTH lines n)
  if(n LESS 2 OR "${lines}" MATCHES "overlap=1")
    message(FATAL_ERROR "at ${label} every song row's rating marks must stay clear of its hover icons (2 rateacts lines, overlap=0):\n${dump}")
  endif()
endfunction()
check_no_cover("${s}" 1280x1600)
foreach(canvas 900x1600 1920x1600)
  root_path(r)
  run(c "${r}key down\nkey down\nkey enter\nwait 100\nkey down\nkey enter\nwait 100\nwait 200\n")
  if(NOT "${c}" MATCHES "\nraterow 1 [0-9]+ [0-9]+ [0-9]+ [0-9]+ stars=0 key=hvsc:2\n")
    message(FATAL_ERROR "at ${canvas} both song rows must draw their rating marks:\n${c}")
  endif()
  check_no_cover("${c}" ${canvas})
endforeach()
set(canvas 1280x1600)
# 5. MAC-RATING-DARK: a click on the fourth rating mark of the first song row stores 4 and the mark stays lit after the
# page is read again (the read raced the rating write and published the old 0).
if(NOT "${s}" MATCHES "\nraterow 0 ([0-9]+) ([0-9]+) ([0-9]+) ([0-9]+) stars=0 key=hvsc:1\n")
  message(FATAL_ERROR "the first song row of the artist must draw unlit rating marks (raterow 0 ... key=hvsc:1):\n${s}")
endif()
math(EXPR rx "${CMAKE_MATCH_1} + ${CMAKE_MATCH_3} * 7 / 10")
math(EXPR ry "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4} / 2")
# 8c4f "Login for all": a logged-out vote opens the login and stores nothing, so this rating click runs logged in.
file(WRITE "${WORK}/cfg/devilbox.token" "test-token\n")
file(WRITE "${WORK}/cfg/devilbox.user" "tester\n")
run(r "${songs}wait 200\nclick ${rx} ${ry}\nwait 1000\n")
execute_process(COMMAND "${SQLITE3}" "${db}" "SELECT rating FROM ratings WHERE key = 'hvsc:1'" OUTPUT_VARIABLE stored OUTPUT_STRIP_TRAILING_WHITESPACE)
if(NOT stored STREQUAL "4")
  message(FATAL_ERROR "a click on the fourth rating mark must store rating 4 for hvsc:1, stored [${stored}]:\n${r}")
endif()
if(NOT "${r}" MATCHES "\nraterow 0 [0-9]+ [0-9]+ [0-9]+ [0-9]+ stars=4 key=hvsc:1\n")
  message(FATAL_ERROR "the clicked rating marks of an HVSC artist song must stay lit (raterow 0 stars=4):\n${r}")
endif()
message(STATUS "source drill Enter: Artists, artist and song rows all activate by keyboard; a rating click on a song row stays lit and no hover icon covers the marks")
