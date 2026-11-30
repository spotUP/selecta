# dui-source-page-search-modland (MAC-MODLAND-SEARCH-NO-SKELETON, I1396/I1552, I1053b). Johan 2026-11-30 (Mac): "modland -> search
# \"mortimer twang\" shows no skeleton loader" and "i get no results either".
# Causes: (1) the skeleton rows (I1396) were drawn only for the library scope; a single online source scope drew a "Searching" label.
# (2) a catalogue source with no synced rows answered SEL_CATALOGUE_NOT_SYNCED and the engine sent no search_done, so the scoped page
# never left the wait and never offered the sync (only the All sources section drew it, and I1206 hides that one).
# Flow as dui-source-page-search: Sources chip, the Modland row, a real click on the top bar field, type twang, Enter.
# Pass A (catalogue never synced): skeleton drawn while waiting (search_spinner skeleton>=1), the search ends (online scope=modland
#   rows=0, wait over) and the page draws the Sync button (search_sync <n> modland).
# Pass B (catalogue synced, one Mortimer Twang row): skeleton drawn, then the hit (online scope=modland rows=1), no Sync button.
get_filename_component(HERE "${CMAKE_CURRENT_LIST_FILE}" DIRECTORY)
include("${HERE}/dui_run.cmake")
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}/cfg")
set(ENV{SELECTA_NET_ALLOW} "127.0.0.1")
set(ENV{SELECTA_CACHE_DIR} "${WORK}/cache")
file(WRITE "${WORK}/cfg/prefs.conf" "library.sync_stale_days=0\n")
set(seed "${WORK}/seed.db")
dui_run(init --db "${seed}" --ui desktop --backend mem --view home --clock fixed)
execute_process(COMMAND "${SQLITE3}" -cmd "PRAGMA trusted_schema=ON" "${seed}"
  "SELECT 1"
  RESULT_VARIABLE rc ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "seed failed: ${err}")
endif()

# Every run starts from the seeded DB (a source row click reorders the list by recency).
function(sp_run outvar input)
  file(WRITE "${WORK}/in.txt" "${input}")
  file(COPY_FILE "${seed}" "${WORK}/library.db")
  dui_run(o --db "${WORK}/library.db" --ui desktop --backend mem --view home --canvas 2000x1400 --clock fixed --stats --input "${WORK}/in.txt")
  set(${outvar} "${o}" PARENT_SCOPE)
endfunction()

sp_run(c0 "wait 300\n")
# The Sources chip (sidechip 4, src/uimodel/browse.c) by its own rect, as source_drill.cmake does: at this width the chips wrap
# (sidechips single=0), so the old "right chevron x5" clicks hit no chip and the list stayed on All (seeded artists first), which
# pushed the Modland row under the player bar and its click opened Now Playing.
if(NOT "${c0}" MATCHES "sidechip 4 ([0-9]+) ([0-9]+) ([0-9]+) ([0-9]+)")
  message(FATAL_ERROR "no Sources chip (sidechip 4) in:\n${c0}")
endif()
math(EXPR rx "${CMAKE_MATCH_1} + ${CMAKE_MATCH_3} / 2")
math(EXPR ry "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4} / 2")
set(sources "click ${rx} ${ry}\nwait 100\n")

# Pass 1: the Sources chip lists the registered sources; find the Modland row.
sp_run(c1 "wait 300\n${sources}wait 300\n")
if(NOT "${c1}" MATCHES "sidelib_row [0-9]+ (-?[0-9]+) (-?[0-9]+) ([0-9]+) ([0-9]+) [^\n]*Modland[^\n]*\n")
  message(FATAL_ERROR "no Modland row under the Sources chip in:\n${c1}")
endif()
math(EXPR mx "${CMAKE_MATCH_1} + ${CMAKE_MATCH_3} / 2")
math(EXPR my "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4} / 2")
set(open "${sources}wait 300\nmove ${mx} ${my}\nclick ${mx} ${my}\nwait 300\n")

# Pass 2: the Modland source page is open; its top bar field searches the catalogue.
sp_run(c2 "wait 300\n${open}")
if(NOT "${c2}" MATCHES "topbar draws=[0-9]+ shown=1 home [-0-9 ]+ field (-?[0-9]+) (-?[0-9]+) ([0-9]+) ([0-9]+) ")
  message(FATAL_ERROR "no top bar field on the Modland page in:\n${c2}")
endif()
math(EXPR kx "${CMAKE_MATCH_1} + ${CMAKE_MATCH_3} / 2")
math(EXPR ky "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4} / 2")

set(typed "move ${kx} ${ky}\nclick ${kx} ${ky}\nwait 50\nkey t\nkey w\nkey a\nkey n\nkey g\nkey enter\nwait 300\nwait 300\nwait 300\nwait 300\n")

# Pass A: nothing synced for Modland.
sp_run(ca "wait 300\n${open}${typed}")
if(NOT "${ca}" MATCHES "nav page=search")
  message(FATAL_ERROR "the top bar search from the Modland page must open the Search page:\n${ca}")
endif()
if(NOT "${ca}" MATCHES "search_spinner drawn=[0-9]+ first_frame_after_fire=-?[0-9]+ cleared=[0-9]+ wait=[0-9]+ skeleton=[1-9]")
  message(FATAL_ERROR "I1396: the Modland search must draw skeleton rows while it waits (skeleton>=1):\n${ca}")
endif()
if(NOT "${ca}" MATCHES "online scope=modland searches=[1-9][0-9]* rows=0 ")
  message(FATAL_ERROR "expected the Modland search to end with 0 rows:\n${ca}")
endif()
if(NOT "${ca}" MATCHES "search_sync [0-9]+ modland ")
  message(FATAL_ERROR "I1053b: a never-synced Modland search must end with the Sync button (search_sync <n> modland):\n${ca}")
endif()

# Pass B: one synced Modland row by Mortimer Twang.
execute_process(COMMAND "${SQLITE3}" -cmd "PRAGMA trusted_schema=ON" "${seed}"
  "INSERT INTO songs(key, source, path, name, artist, album, format, added) VALUES ('modland:Protracker/Mortimer Twang/twang tune.mod','modland','Protracker/Mortimer Twang/twang tune.mod','twang tune','Mortimer Twang','','MOD',507)"
  RESULT_VARIABLE rc ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "seed failed: ${err}")
endif()
sp_run(cb "wait 300\n${open}${typed}")
if(NOT "${cb}" MATCHES "search_spinner drawn=[0-9]+ first_frame_after_fire=-?[0-9]+ cleared=[0-9]+ wait=[0-9]+ skeleton=[1-9]")
  message(FATAL_ERROR "I1396: the synced Modland search must draw skeleton rows while it waits (skeleton>=1):\n${cb}")
endif()
if(NOT "${cb}" MATCHES "online scope=modland searches=[1-9][0-9]* rows=1 ")
  message(FATAL_ERROR "the synced Mortimer Twang row must come back from the Modland search (rows=1):\n${cb}")
endif()
if("${cb}" MATCHES "search_sync [0-9]+ modland ")
  message(FATAL_ERROR "a synced Modland search must not offer the sync:\n${cb}")
endif()
