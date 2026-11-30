# dui-source-page-search-only (MAC-ONLINE-SEARCH-LIVE): the find field of a search-only source page searches that source.
# Johan 2026-11-30 (Mac): "Sidebar > Mixcloud, search techno: 0 entries". A search-only source (Mixcloud, Jamendo, Modules.pl) never
# syncs, so its page has no loaded rows; the page field filtered those rows (COLLECTION_VIEW, LIST-FILTERS-D4F7) and found nothing.
# The field of such a page now opens the Search page scoped to the source, the same route the top bar field takes (I1229).
# Modules.pl stands in for Mixcloud (both syncable=0; Modules.pl has the recorded fixture). -DSELECTA -DWORK -DNETWORK
# Flow through the real input path: the Sources chip (right chevron x5), the Modules.pl row, a click on the PAGE find field
# (rect from the collection dump line), then c h i p Enter.
# Proof: nav page=search and `online scope=modulespl searches>=1 rows=3` (the fixture's three hits).
# Before the fix the run stays on the collection page with q=[chip] shown=0 and the online search never runs.
get_filename_component(HERE "${CMAKE_CURRENT_LIST_FILE}" DIRECTORY)
include("${HERE}/dui_run.cmake")
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
file(READ "${NETWORK}/port" port)
string(STRIP "${port}" port)
set(fx "http://127.0.0.1:${port}")
set(ENV{SELECTA_NET_ALLOW} "127.0.0.1")
set(ENV{SELECTA_NET_MAP} "www.modules.pl=${fx},radio.modules.pl=${fx},fixture.test=${fx}")
# the other searchable sources point at the fixture host (404 = search_failed, no real network), as in search_online.cmake
set(ENV{SELECTA_ARCHIVEORG_BASE} "http://fixture.test")
set(ENV{SELECTA_RADIO_BROWSER} "http://fixture.test")
set(ENV{SELECTA_CCMIXTER_BASE} "http://fixture.test")
set(ENV{SELECTA_JAMENDO_API} "http://fixture.test")
unset(ENV{SELECTA_JAMENDO_CLIENT_ID})
set(ENV{SELECTA_MODULESPL_SITE} "http://www.modules.pl")
unset(ENV{SELECTA_MIRROR})
set(ENV{SELECTA_MIRRORS_MODULESPL} "http://www.modules.pl/modules/")
set(ENV{SELECTA_CACHE_DIR} "${WORK}/cache")

# Every run starts from a fresh DB and config (a source row click reorders the list by recency). 2200 px tall: the Modules.pl
# row sits below 1400 px in the alphabetical Sources list.
function(sp_run outvar input)
  file(WRITE "${WORK}/in.txt" "${input}")
  file(REMOVE "${WORK}/library.db")
  file(REMOVE_RECURSE "${WORK}/cfg")
  dui_run(o --db "${WORK}/library.db" --ui desktop --backend mem --view home --canvas 2000x2200 --clock fixed --stats --input "${WORK}/in.txt")
  set(${outvar} "${o}" PARENT_SCOPE)
endfunction()

sp_run(c0 "wait 300\n")
if(NOT "${c0}" MATCHES "sidechev L [0-9]+ [0-9]+ [0-9]+ [0-9]+ R ([0-9]+) ([0-9]+) ([0-9]+) ([0-9]+)")
  message(FATAL_ERROR "no sidechev in:\n${c0}")
endif()
math(EXPR rx "${CMAKE_MATCH_1} + ${CMAKE_MATCH_3} / 2")
math(EXPR ry "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4} / 2")
set(sources "")
foreach(k RANGE 1 5)
  string(APPEND sources "click ${rx} ${ry}\nwait 100\n")
endforeach()

# Pass 1: the Sources chip lists the registered sources; find the Modules.pl row.
sp_run(c1 "wait 300\n${sources}wait 300\n")
if(NOT "${c1}" MATCHES "sidelib_row [0-9]+ (-?[0-9]+) (-?[0-9]+) ([0-9]+) ([0-9]+) [^\n]*Modules\\.pl[^\n]*\n")
  message(FATAL_ERROR "no Modules.pl row under the Sources chip in:\n${c1}")
endif()
math(EXPR mx "${CMAKE_MATCH_1} + ${CMAKE_MATCH_3} / 2")
math(EXPR my "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4} / 2")
set(open "${sources}wait 300\nmove ${mx} ${my}\nclick ${mx} ${my}\nwait 300\n")

# Pass 2: the Modules.pl source page is open with its find field; read the field rectangle.
sp_run(c2 "wait 300\n${open}")
if(NOT "${c2}" MATCHES "nav page=collection")
  message(FATAL_ERROR "the Modules.pl row must open its source page:\n${c2}")
endif()
if(NOT "${c2}" MATCHES "collection kind=source [^\n]* find=([0-9]+),([0-9]+),([0-9]+),([0-9]+)")
  message(FATAL_ERROR "no find field on the Modules.pl page in:\n${c2}")
endif()
math(EXPR fx_ "${CMAKE_MATCH_1} + ${CMAKE_MATCH_3} / 2")
math(EXPR fy_ "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4} / 2")
if(NOT "${c2}" MATCHES "collection_tools shown=1 field=1\n")
  message(FATAL_ERROR "the Modules.pl page must show its find field (collection_tools shown=1 field=1):\n${c2}")
endif()

# Pass 3: Johan's path: click the page field, type chip, wait for the fixture (its first byte comes after 4 s, I816).
set(typed "wait 300\n${open}move ${fx_} ${fy_}\nclick ${fx_} ${fy_}\nwait 50\nkey c\nkey h\nkey i\nkey p\nkey enter\n")
foreach(i RANGE 1 6)
  string(APPEND typed "wait 300\n")
endforeach()
sp_run(c3 "${typed}")
if(NOT "${c3}" MATCHES "nav page=search")
  message(FATAL_ERROR "the find field of a search-only source page must open the Search page:\n${c3}")
endif()
if(NOT "${c3}" MATCHES "online scope=modulespl searches=[1-9][0-9]* rows=3 ")
  message(FATAL_ERROR "chip typed in the Modules.pl page field must return the three fixture hits (online scope=modulespl searches>=1 rows=3):\n${c3}")
endif()
