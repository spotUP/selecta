# dui-source-page-search-only (MAC-ONLINE-SEARCH-LIVE): the find field of a search-only source page searches that source.
# Johan 2026-11-30 (Mac): "Sidebar > Mixcloud, search techno: 0 entries". A search-only source (Mixcloud, Bandcamp, SoundCloud, Vimeo, YouTube) never
# syncs, so its page has no loaded rows; the page field filtered those rows (COLLECTION_VIEW, LIST-FILTERS-D4F7) and found nothing.
# The field of such a page now opens the Search page scoped to the source, the same route the top bar field takes (I1229).
# Mixcloud itself (syncable=0): Modules.pl stood in until I1521b (7bff6d401) made it syncable from the UHC index, after which
# its field rightly filters the synced rows. -DSELECTA -DWORK
# Flow through the real input path: the Sources chip (sidechip 4), the Mixcloud row, a click on the PAGE find field
# (rect from the collection dump line), then t e c h n o Enter.
# Proof: nav page=search and `online scope=mixcloud searches>=1 rows=2` (the two shows of the fake API answer).
# Before the fix the run stays on the collection page with q=[techno] shown=0 and the online search never runs.
get_filename_component(HERE "${CMAKE_CURRENT_LIST_FILE}" DIRECTORY)
include("${HERE}/dui_run.cmake")
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
dui_offline_net("")
# Mixcloud searches through curl (bypasses SELECTA_NET_MAP): the offline fake curl answers the API search for techno with two shows
# and a user object (skipped), the shape tests/net/ytdlp_site_curlsearch.cmake proves; every other URL fails at once (exit 22).
file(WRITE "${WORK}/mixcloud.json" "{\"data\":[
{\"key\": \"/dj_one/techno-mix/\",\"name\": \"Techno Mix\",\"user\": {\"key\": \"/dj_one/\",\"name\": \"DJ One\"},\"audio_length\": 3600},
{\"key\": \"/dj_one/\",\"name\": \"DJ One\"},
{\"key\": \"/dj-two/techno-night/\",\"name\": \"Techno Night\",\"user\": {\"key\": \"/dj-two/\",\"name\": \"DJ Two\"},\"audio_length\": 120}
]}")
file(WRITE "${WORK}/offline-bin/curl" "#!/bin/sh
case \" $* \" in
  *api.mixcloud.com/search/?q=techno*) exec cat \"${WORK}/mixcloud.json\";;
esac
exit 22
")
set(ENV{SELECTA_CACHE_DIR} "${WORK}/cache")

# Every run starts from a fresh DB and config (a source row click reorders the list by recency). 2200 px tall: the Mixcloud
# row sits low in the alphabetical Sources list.
function(sp_run outvar input)
  file(WRITE "${WORK}/in.txt" "${input}")
  file(REMOVE "${WORK}/library.db")
  file(REMOVE_RECURSE "${WORK}/cfg")
  dui_run(o --db "${WORK}/library.db" --ui desktop --backend mem --view home --canvas 2000x2200 --clock fixed --stats --input "${WORK}/in.txt")
  set(${outvar} "${o}" PARENT_SCOPE)
endfunction()

sp_run(c0 "wait 300\n")
# The Sources chip (sidechip 4, src/uimodel/browse.c) by its own rect, as source_drill.cmake does: at this width the chips wrap
# (sidechips single=0), so the old "right chevron x5" clicks hit no chip and the list stayed on All, which can
# push a row under the player bar so its click opens Now Playing.
if(NOT "${c0}" MATCHES "sidechip 4 ([0-9]+) ([0-9]+) ([0-9]+) ([0-9]+)")
  message(FATAL_ERROR "no Sources chip (sidechip 4) in:\n${c0}")
endif()
math(EXPR rx "${CMAKE_MATCH_1} + ${CMAKE_MATCH_3} / 2")
math(EXPR ry "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4} / 2")
set(sources "click ${rx} ${ry}\nwait 100\n")

# Pass 1: the Sources chip lists the registered sources; find the Mixcloud row.
sp_run(c1 "wait 300\n${sources}wait 300\n")
if(NOT "${c1}" MATCHES "sidelib_row [0-9]+ (-?[0-9]+) (-?[0-9]+) ([0-9]+) ([0-9]+) [^\n]*Mixcloud[^\n]*\n")
  message(FATAL_ERROR "no Mixcloud row under the Sources chip in:\n${c1}")
endif()
math(EXPR mx "${CMAKE_MATCH_1} + ${CMAKE_MATCH_3} / 2")
math(EXPR my "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4} / 2")
set(open "${sources}wait 300\nmove ${mx} ${my}\nclick ${mx} ${my}\nwait 300\n")

# Pass 2: the Mixcloud source page is open with its find field; read the field rectangle.
sp_run(c2 "wait 300\n${open}")
if(NOT "${c2}" MATCHES "nav page=collection")
  message(FATAL_ERROR "the Mixcloud row must open its source page:\n${c2}")
endif()
if(NOT "${c2}" MATCHES "collection kind=source [^\n]* find=([0-9]+),([0-9]+),([0-9]+),([0-9]+)")
  message(FATAL_ERROR "no find field on the Mixcloud page in:\n${c2}")
endif()
math(EXPR fx_ "${CMAKE_MATCH_1} + ${CMAKE_MATCH_3} / 2")
math(EXPR fy_ "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4} / 2")
if(NOT "${c2}" MATCHES "collection_tools shown=1 field=1\n")
  message(FATAL_ERROR "the Mixcloud page must show its find field (collection_tools shown=1 field=1):\n${c2}")
endif()

# Pass 3: Johan's path: click the page field, type techno, wait for the fake API answer.
set(typed "wait 300\n${open}move ${fx_} ${fy_}\nclick ${fx_} ${fy_}\nwait 50\nkey t\nkey e\nkey c\nkey h\nkey n\nkey o\nkey enter\n")
foreach(i RANGE 1 6)
  string(APPEND typed "wait 300\n")
endforeach()
sp_run(c3 "${typed}")
if(NOT "${c3}" MATCHES "nav page=search")
  message(FATAL_ERROR "the find field of a search-only source page must open the Search page:\n${c3}")
endif()
if(NOT "${c3}" MATCHES "online scope=mixcloud searches=[1-9][0-9]* rows=2 ")
  message(FATAL_ERROR "techno typed in the Mixcloud page field must return the two shows (online scope=mixcloud searches>=1 rows=2):\n${c3}")
endif()
