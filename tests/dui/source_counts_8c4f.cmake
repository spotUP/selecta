# dui-source-counts-8c4f (RETEST8-SRC-8C4F, Johan 2026-11-30 on the Mac):
#   1. Mixcloud showed "18 songs" and YouTube "997 songs" in the sidebar. A search-only source (search, no sync) has no catalogue,
#      so its played-song count is no count: the sidebar sub and the source page header say "Search only" whatever source_songs holds.
#   2. The Jamendo page showed 0 songs and no hint: an empty synced source page now names how to fill it.
#   3. The Sources chip listed playlists: the HippoPlayer playlist group (SEL_SOURCE_PLAYLISTS_ONLY) came back as a Sources row
#      once its synced .prg playlists put songs under source 'hippo' (items.c PART_SOURCE took every source_songs id with n>0).
# Seed after an init run: two playlists, source_songs hippo=3 and mixcloud=18. Real input path: the Sources chip click, then the
# Mixcloud and Jamendo row clicks. Reads sidelib_row / sidelib_src and the collection_head dump line. -DSELECTA -DWORK
get_filename_component(HERE "${CMAKE_CURRENT_LIST_FILE}" DIRECTORY)
include("${HERE}/dui_run.cmake")
find_program(SQLITE3 sqlite3)
if(NOT SQLITE3)
  message(FATAL_ERROR "dui-source-counts-8c4f needs the sqlite3 command line tool to seed the library")
endif()
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
dui_offline_net("")
set(db "${WORK}/lib.db")
set(args --ui desktop --backend mem --view home --canvas 2000x2200 --clock fixed --stats --db "${db}")
dui_run(init ${args})
execute_process(COMMAND "${SQLITE3}" -cmd "PRAGMA trusted_schema=ON" "${db}"
  "INSERT INTO playlists(name) VALUES('My Mix'),('Chill'); INSERT INTO source_songs(source,n) VALUES('hippo',3),('mixcloud',18);"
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

# 3. No playlist group under the Sources chip.
if("${c1}" MATCHES "sidelib_row [^\n]* kind=7 HippoPlayer\n")
  message(FATAL_ERROR "the Sources chip lists the HippoPlayer playlist group (${CMAKE_MATCH_0}):\n${c1}")
endif()
# 1. The sidebar sub of a search-only source with played songs.
if(NOT "${c1}" MATCHES "sidelib_src [0-9]+ mixcloud sub=\\[([^]]*)\\]")
  message(FATAL_ERROR "no Mixcloud row under the Sources chip:\n${c1}")
endif()
if(NOT "${CMAKE_MATCH_1}" MATCHES "^Source [^ ]+ Search only$")  # browse.c sel_uim_library_item_subtitle: kind word, bullet, sub
  message(FATAL_ERROR "Mixcloud sidebar sub is [${CMAKE_MATCH_1}], want [Source - Search only] (source_songs holds 18)")
endif()

function(sc_open outvar name)
  sc_run(cl "${sources}")  # fresh rows: an earlier open moves its source to row 0 (recency), so c1 positions go stale
  if(NOT "${cl}" MATCHES "sidelib_row [0-9]+ (-?[0-9]+) (-?[0-9]+) ([0-9]+) ([0-9]+) [^\n]* ${name}\n")
    message(FATAL_ERROR "no ${name} row under the Sources chip:\n${cl}")
  endif()
  math(EXPR mx "${CMAKE_MATCH_1} + ${CMAKE_MATCH_3} / 2")
  math(EXPR my "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4} / 2")
  sc_run(o "${sources}move ${mx} ${my}\nclick ${mx} ${my}\nwait 300\nwait 300\n")
  if(NOT "${o}" MATCHES "collection_head count=\\[([^]]*)\\] empty=\\[([^]]*)\\]")
    message(FATAL_ERROR "no collection_head line after the ${name} click:\n${o}")
  endif()
  set(${outvar}_count "${CMAKE_MATCH_1}" PARENT_SCOPE)
  set(${outvar}_empty "${CMAKE_MATCH_2}" PARENT_SCOPE)
endfunction()

# 1. The Mixcloud page header.
sc_open(mc Mixcloud)
if(NOT "${mc_count}" STREQUAL "Search only")
  message(FATAL_ERROR "Mixcloud page header count is [${mc_count}], want [Search only]")
endif()
# 2. The Jamendo page (synced source, no rows) names how to fill it.
sc_open(jm Jamendo)
if(NOT "${jm_empty}" MATCHES "^No songs synced yet")
  message(FATAL_ERROR "the empty Jamendo page shows no hint (empty=[${jm_empty}], count=[${jm_count}])")
endif()
