# dui-source-aminet-8c4f (AMINET-CRASH-8C4F, Johan 2026-11-30 on the Mac): clicking the Aminet row under the Sources chip crashed Selecta.
# Aminet is a module archive with a catalogue, so its page is the drill root (engine drill_build), whose format list query runs
# drill_op (library/db/items.c). drill_op handed the row sink a const char* f[8], but SEL_COLLECTION rows are 9 fields since I1392g
# (genre.c row_fields), so row_keep read f[8] past the array: strlen on stack garbage, EXC_BAD_ACCESS on the library worker.
# Seed after an init run: Aminet-shaped songs (source aminet, format "Aminet module", mods/<dir>/<name>.lha paths, as in Johan's db).
# Real input path: the Sources chip click, then the Aminet row click. Passes when the run exits 0 and the drill root rows draw.
# -DSELECTA -DWORK
get_filename_component(HERE "${CMAKE_CURRENT_LIST_FILE}" DIRECTORY)
include("${HERE}/dui_run.cmake")
if(NOT SQLITE3)
  find_program(SQLITE3 sqlite3)
endif()
if(NOT SQLITE3)
  message(FATAL_ERROR "dui-source-aminet-8c4f needs the sqlite3 command line tool to seed the library")
endif()
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
dui_offline_net("")
set(db "${WORK}/lib.db")
set(args --ui desktop --backend mem --view home --canvas 2000x2200 --clock fixed --stats --db "${db}")
dui_run(init ${args})
execute_process(COMMAND "${SQLITE3}" -cmd "PRAGMA trusted_schema=ON" "${db}"
  "WITH RECURSIVE n(i) AS (SELECT 1 UNION ALL SELECT i + 1 FROM n WHERE i < 2000)
   INSERT INTO songs(key, source, path, name, artist, format, year, added)
   SELECT 'aminet:mods/' || (CASE i % 4 WHEN 0 THEN 'blkha' WHEN 1 THEN '8voic' WHEN 2 THEN 'instr' ELSE 'misc' END) || '/Beat_for_my_sweet_remix_' || i || '.lha',
          'aminet', 'mods/' || (CASE i % 4 WHEN 0 THEN 'blkha' WHEN 1 THEN '8voic' WHEN 2 THEN 'instr' ELSE 'misc' END) || '/Beat_for_my_sweet_remix_' || i || '.lha',
          'Beat for my sweet remix ' || i, 'Artist ' || (i % 50), 'Aminet module', 1990 + i % 30, 1700000000 + i FROM n;"
  RESULT_VARIABLE rc ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "seeding failed: ${err}")
endif()

function(sc_run outvar input)
  file(WRITE "${WORK}/in.txt" "${input}")
  dui_run(o ${args} --input "${WORK}/in.txt")
  set(${outvar} "${o}" PARENT_SCOPE)
endfunction()

sc_run(c0 "wait 300\n")
if(NOT "${c0}" MATCHES "sidechip 3 ([0-9]+) ([0-9]+) ([0-9]+) ([0-9]+)")
  message(FATAL_ERROR "no Sources chip (sidechip 3) in:\n${c0}")
endif()
math(EXPR rx "${CMAKE_MATCH_1} + ${CMAKE_MATCH_3} / 2")
math(EXPR ry "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4} / 2")
set(sources "wait 300\nclick ${rx} ${ry}\nwait 300\n")
sc_run(c1 "${sources}")
if(NOT "${c1}" MATCHES "sidelib_row [0-9]+ (-?[0-9]+) (-?[0-9]+) ([0-9]+) ([0-9]+) [^\n]* Aminet\n")
  message(FATAL_ERROR "no Aminet row under the Sources chip:\n${c1}")
endif()
math(EXPR mx "${CMAKE_MATCH_1} + ${CMAKE_MATCH_3} / 2")
math(EXPR my "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4} / 2")
# The crash: dui_run fails the test on any non-zero exit (a SIGSEGV included).
sc_run(o "${sources}move ${mx} ${my}\nclick ${mx} ${my}\nwait 300\nwait 300\n")
if(NOT "${o}" MATCHES "collection_head ")
  message(FATAL_ERROR "no collection_head line after the Aminet click:\n${o}")
endif()
