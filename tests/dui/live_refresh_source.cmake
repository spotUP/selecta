# dui-live-refresh-source (I1077a, plan 2026-11-05-I1077-live-view-refresh.md): an open source page follows a library write it did not
# start. -DSELECTA -DWORK
#   Bug (Johan, Mac): the Podcasts page stays empty after Sync until he switches source. A sync end moves library_serial, but the
#   desktop only re-reads folders on it; state.collection (the open source page) is never re-read, and library_reloads stays 0.
#   Scenario: the test source plugin testsrc (its sync writes 3 songs through the catalogue service, the same path a podcast sync
#   takes; no network) is seeded with one row. A click on its sidebar row opens its page; the script then sends `exec LIBRARY_SYNC testsrc`
#   (the line a CLI or ARexx client sends; no source switch, no page change). The dump must show the Formats level (drill rows=) grown by
#   the synced format and library_reloads>=1. RED on main: rows stay at the seed count.
get_filename_component(HERE "${CMAKE_CURRENT_LIST_FILE}" DIRECTORY)
include("${HERE}/dui_run.cmake")
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
find_program(SQLITE3 sqlite3)
if(NOT SQLITE3)
  message(FATAL_ERROR "dui-live-refresh-source needs the sqlite3 command line tool to seed the library")
endif()
set(db "${WORK}/lib.db")
set(common --ui desktop --backend mem --view home --clock fixed --stats --db "${db}" --canvas 1280x1600)
dui_run(init ${common})
execute_process(COMMAND "${SQLITE3}" -cmd "PRAGMA trusted_schema=ON" "${db}"
  "DROP TRIGGER IF EXISTS songs_ai; INSERT INTO songs(key, source, path, name, artist, album, format, added) VALUES ('testsrc:z', 'testsrc', 'z/x.mod', 'seed', 'Probe', '', 'ZSeedFormat', 1)"
  RESULT_VARIABLE rc ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "seeding the source failed (rc=${rc}, sqlite3=${SQLITE3}, db=${db}): ${err}")
endif()
file(COPY_FILE "${db}" "${WORK}/base.db")

function(side_row out dump name)
  if(NOT "${dump}" MATCHES "sidelib_row [0-9]+ ([0-9]+) ([0-9]+) ([0-9]+) ([0-9]+) pinned=[01] open=[01] kind=7 ${name}\n")
    message(FATAL_ERROR "no sidebar row of kind 7 '${name}' in:\n${dump}")
  endif()
  math(EXPR cx "${CMAKE_MATCH_1} + ${CMAKE_MATCH_3} / 2")
  math(EXPR cy "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4} / 2")
  set(${out} "${cx} ${cy}" PARENT_SCOPE)
endfunction()

file(WRITE "${WORK}/idle.txt" "wait 100\n")
dui_run(idle ${common} --input "${WORK}/idle.txt")
# Every source plugin is a sidebar row in name order; the sources added since this test was written (AmigaRemix, AMP, Bandcamp,
# Cat Rave, Mixcloud, Remix.Kwed.org, SoundCloud) pushed Test Source below the 1600 px canvas. The Sources chip (index 4, as in
# source_drill.cmake) narrows the list to the source rows first.
if(NOT "${idle}" MATCHES "sidechip 4 ([0-9]+) ([0-9]+) ([0-9]+) ([0-9]+)")
  message(FATAL_ERROR "no sidechip 4 in:\n${idle}")
endif()
math(EXPR chx "${CMAKE_MATCH_1} + ${CMAKE_MATCH_3} / 2")
math(EXPR chy "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4} / 2")
set(chip "click ${chx} ${chy}\nwait 300\n")
file(WRITE "${WORK}/chip.txt" "${chip}")
file(COPY_FILE "${WORK}/base.db" "${db}")
dui_run(chipped ${common} --input "${WORK}/chip.txt")
side_row(src_xy "${chipped}" "Test Source")

# The source page is a drill (source_drill.cmake): the root level lists Formats, Platforms, Artists, New; the Formats level lists one row
# per format in the library. The seed has a format of its own, the sync adds ProTracker, so the Formats row count must grow by one.
file(WRITE "${WORK}/root.txt" "${chip}click ${src_xy}\nwait 100\n")
file(COPY_FILE "${WORK}/base.db" "${db}")
dui_run(root ${common} --input "${WORK}/root.txt")
if(NOT "${root}" MATCHES "\ndrill [^\n]* row0=(-?[0-9]+),(-?[0-9]+),([0-9]+),([0-9]+)")
  message(FATAL_ERROR "no drill row0 in:\n${root}")
endif()
math(EXPR r0x "${CMAKE_MATCH_1} + ${CMAKE_MATCH_3} / 2")
math(EXPR r0y "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4} / 2")
function(drill_rows out dump)
  if(NOT "${dump}" MATCHES "\ndrill ([^\n]* )?rows=([0-9]+)")
    message(FATAL_ERROR "no drill rows in:\n${dump}")
  endif()
  set(${out} "${CMAKE_MATCH_2}" PARENT_SCOPE)
endfunction()

# Control: with no sync, the Formats level lists the seeded format.
file(WRITE "${WORK}/ctl.txt" "${chip}click ${src_xy}\nwait 100\nclick ${r0x} ${r0y}\nwait 600\n")
file(COPY_FILE "${WORK}/base.db" "${db}")
dui_run(ctl ${common} --input "${WORK}/ctl.txt")
drill_rows(before "${ctl}")
if(NOT "${ctl}" MATCHES "\ndrill ([^\n]* )?page=2 ")
  message(FATAL_ERROR "control: the Formats level did not open:\n${ctl}")
endif()

file(WRITE "${WORK}/live.txt" "${chip}click ${src_xy}\nwait 100\nclick ${r0x} ${r0y}\nwait 100\nexec LIBRARY_SYNC testsrc ${WORK}\nwait 600\n")
file(COPY_FILE "${WORK}/base.db" "${db}")
dui_run(o ${common} --input "${WORK}/live.txt")
drill_rows(after "${o}")
if(NOT "${o}" MATCHES "library_reloads=([0-9]+) ")
  message(FATAL_ERROR "no library_reloads in:\n${o}")
endif()
set(reloads "${CMAKE_MATCH_1}")
math(EXPR want "${before} + 1")
if(NOT after EQUAL want OR reloads LESS 1)
  message(FATAL_ERROR "I1077a RED: the open source page did not follow the sync: Formats rows ${after} (want ${want}: ${before} seeded + ProTracker), library_reloads=${reloads} (want >=1)")
endif()

# I1077c sentinel and coalescing bound: the engine published the generation (the new code ran) and followed it with its models, and one
# sync of three songs made a handful of publishes, never one per written row or per pump.
if(NOT "${o}" MATCHES "lib_gen publishes=([0-9]+) followed=([0-9]+) sources_serial=([0-9]+)")
  message(FATAL_ERROR "no lib_gen line in:\n${o}")
endif()
set(pubs "${CMAKE_MATCH_1}")
set(fol "${CMAKE_MATCH_2}")
if(pubs LESS 1 OR fol LESS 1 OR pubs GREATER 12)
  message(FATAL_ERROR "I1077c: lib_gen publishes=${pubs} followed=${fol} (want 1..12: coalesced, and the models followed)")
endif()
message(STATUS "I1077 evidence: Formats rows ${before} -> ${after}, library_reloads=${reloads}, lib_gen publishes=${pubs} followed=${fol}")

# MODLAND-JUMP-8C4F (Johan, Mac build 11: the Modland list "jumps back to the top randomly when i scroll down"): a re-read of the open
# source page must keep the scroll. A library write (here the sync; on the Mac a cover lookup's write) republishes the drill page, and
# pls_reload_run reset pls_scroll to 0 whenever it was >= pls_vn, the SONG count: a drill level (Formats, Modland's groups) holds no songs,
# so pls_vn is 0 and every re-read sent the list to the top. Seed 120 formats so the Formats level scrolls, wheel down, sync, and the
# plsbar sentinel must still show the scroll the wheel set.
set(fmt_sql "DROP TRIGGER IF EXISTS songs_ai;")
foreach(i RANGE 1 120)
  string(APPEND fmt_sql " INSERT INTO songs(key, source, path, name, artist, album, format, added) VALUES ('testsrc:f${i}', 'testsrc', 'f/${i}.mod', 'f${i}', 'Probe', '', 'ZFmt${i}', 1);")
endforeach()
file(COPY_FILE "${WORK}/base.db" "${db}")
execute_process(COMMAND "${SQLITE3}" -cmd "PRAGMA trusted_schema=ON" "${db}" "${fmt_sql}" RESULT_VARIABLE rc ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "seeding 120 formats failed (rc=${rc}): ${err}")
endif()
file(COPY_FILE "${db}" "${WORK}/many.db")
set(wheels "")
foreach(n RANGE 1 6)
  string(APPEND wheels "wheel 0 -200\nwait 30\n")
endforeach()
set(scrolled "${chip}click ${src_xy}\nwait 100\nclick ${r0x} ${r0y}\nwait 300\nresize 1280 700\nwait 200\nmove 800 500\n${wheels}")
file(WRITE "${WORK}/scroll_ctl.txt" "${scrolled}wait 600\n")
dui_run(sc ${common} --input "${WORK}/scroll_ctl.txt")
if(NOT "${sc}" MATCHES "plsbar [0-9 ]+handle [0-9 ]+scroll ([0-9]+) max ([0-9]+)")
  message(FATAL_ERROR "MODLAND-JUMP-8C4F control: no plsbar line on the 120-row Formats level:\n${sc}")
endif()
set(sc_scroll "${CMAKE_MATCH_1}")
if(sc_scroll LESS 1)
  message(FATAL_ERROR "MODLAND-JUMP-8C4F control: the wheel did not scroll the Formats level (scroll=${sc_scroll}):\n${sc}")
endif()
# MODLAND-WHEEL-8C4F (Johan: "scrolling is too slow i have to scroll like crazy with the scrollwheel"): the collection page moved one
# row slot per wheel event whatever its size. A whole notch now moves three rows like every other list, a 4-notch spin twelve, and
# trackpad fractions gather pixels into rows (1.5 + 0.5 units at 16 px = one 32 px row).
foreach(case "1:3" "4:12" "1.5,0.5:1")
  string(REPLACE ":" ";" cl "${case}")
  list(GET cl 0 ds)
  list(GET cl 1 want)
  string(REPLACE "," ";" ds "${ds}")
  set(w "")
  foreach(dv IN LISTS ds)
    string(APPEND w "wheel 0 -${dv}\nwait 30\n")
  endforeach()
  file(COPY_FILE "${WORK}/many.db" "${db}")
  file(WRITE "${WORK}/wheel_amt.txt" "${chip}click ${src_xy}\nwait 100\nclick ${r0x} ${r0y}\nwait 300\nresize 1280 700\nwait 200\nmove 800 500\n${w}wait 100\n")
  dui_run(wa ${common} --input "${WORK}/wheel_amt.txt")
  if(NOT "${wa}" MATCHES "plsbar [0-9 ]+handle [0-9 ]+scroll ([0-9]+) max ([0-9]+)")
    message(FATAL_ERROR "MODLAND-WHEEL-8C4F: no plsbar line after wheel ${case}:\n${wa}")
  endif()
  if(NOT CMAKE_MATCH_1 EQUAL want)
    message(FATAL_ERROR "MODLAND-WHEEL-8C4F RED: wheel ${case} moved the Formats level to slot ${CMAKE_MATCH_1}, want ${want} (max ${CMAKE_MATCH_2}):\n${wa}")
  endif()
endforeach()
file(COPY_FILE "${WORK}/many.db" "${db}")
file(WRITE "${WORK}/scroll_live.txt" "${scrolled}wait 100\nexec LIBRARY_SYNC testsrc ${WORK}\nwait 600\n")
dui_run(sl ${common} --input "${WORK}/scroll_live.txt")
if(NOT "${sl}" MATCHES "library_reloads=([0-9]+) " OR CMAKE_MATCH_1 LESS 1)
  message(FATAL_ERROR "MODLAND-JUMP-8C4F: the sync did not reach the page (no library reload):\n${sl}")
endif()
if(NOT "${sl}" MATCHES "plsbar [0-9 ]+handle [0-9 ]+scroll ([0-9]+) max ([0-9]+)")
  message(FATAL_ERROR "MODLAND-JUMP-8C4F: no plsbar line after the sync:\n${sl}")
endif()
if(NOT CMAKE_MATCH_1 EQUAL sc_scroll)
  message(FATAL_ERROR "MODLAND-JUMP-8C4F RED: the re-read of the scrolled Formats level moved the scroll ${sc_scroll} -> ${CMAKE_MATCH_1}:\n${sl}")
endif()
message(STATUS "MODLAND-JUMP-8C4F evidence: scroll ${sc_scroll} kept across the sync re-read")
