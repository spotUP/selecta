# dui-search-online (I406a): the desktop Search page searches an online source (Modules.pl), through the real shell and the
# scripted --input feeder, against the recorded www.modules.pl fixture (no real network, --output null: no audio).
# -DSELECTA -DSONGS -DWORK -DNETWORK=<net fixture work dir>
#  1. the Modules.pl scope chip + typed "chip" send SOURCE_SEARCH; the fixture answers 3 playable rows (`online ... rows=3`,
#     searches>=1 is the sentinel that the worker search ran);
#  2. a double click on the first row plays it (I1540; a single click selects): plays=1 and the engine's `song` is modulespl:<path>;
#  3. the scope is remembered: a restart with the same config dir comes back with scope=modulespl (pref search.last_source);
#  4. (I1019h, I1397) neither the Search page nor the Modules.pl source page has a radio button: Modules.pl Radio is a row of the
#     Radios playlist (src/library/radio.c), which a scripted run does not seed;
#  5. (I816) the fixture delays the first byte of the chip search by 4 s, past the client's 3 s default: rows=3 only
#     arrives because the plugin asks for the longer first-byte wait;
#  5b. (I406b, I994e) playing a hit pins it and every hit PLAY_CONTEXT queues behind it: pins=3 pin_rows=3 for the 3 rows (the sentinel that the library pin ran, 0 after a search alone),
#     and after a restart without a search the SOURCES row modulespl counts 3 songs (the saved rows);
#  6. (I814, I1521b) the modulespl SOURCES row is due=0 syncable=1: it syncs its catalogue from the UHC index, never due on a fresh library.
get_filename_component(HERE "${CMAKE_CURRENT_LIST_FILE}" DIRECTORY)
include("${HERE}/dui_run.cmake")
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
file(READ "${NETWORK}/port" port)
string(STRIP "${port}" port)
set(fx "http://127.0.0.1:${port}")
set(ENV{SELECTA_NET_ALLOW} "127.0.0.1")
set(ENV{SELECTA_NET_MAP} "www.modules.pl=${fx},radio.modules.pl=${fx},fixture.test=${fx}")
# I1024a: archive.org is a searchable source now; point it at the fixture host (no advancedsearch route there,
# so 404 = search_failed, and no real network is touched)
set(ENV{SELECTA_ARCHIVEORG_BASE} "http://fixture.test")
# I1024d: radiobrowser searches too; same 404 = search_failed
set(ENV{SELECTA_RADIO_BROWSER} "http://fixture.test")
# I1024e: ccmixter searches too; same 404 = search_failed
set(ENV{SELECTA_CCMIXTER_BASE} "http://fixture.test")
# I1024b: jamendo searches too; same 404 = search_failed (no client id set: no request at all)
set(ENV{SELECTA_JAMENDO_API} "http://fixture.test")
unset(ENV{SELECTA_JAMENDO_CLIENT_ID})
set(ENV{SELECTA_MODULESPL_SITE} "http://www.modules.pl")
unset(ENV{SELECTA_MIRROR})
set(ENV{SELECTA_MIRRORS_MODULESPL} "http://www.modules.pl/modules/")
set(ENV{SELECTA_CACHE_DIR} "${WORK}/cache")
# B39-REGRESSION-8C4F: stub yt-dlp/curl/YouTube Music too (CTFIX-D4F7); the fixture map above stays. Without it the typed
# query reached live YouTube/SoundCloud/Mixcloud: extra badges, slow sources, a late quit, shifted rows.
dui_offline_net("")
execute_process(COMMAND "${CMAKE_COMMAND}" -E true)

set(SO_CANVAS 2000x800) # I1053a: the archive sources are searchable now, so the chip row reaches past 1280 px (wrap: I1054)
function(so_run outvar input)
  file(WRITE "${WORK}/in.txt" "${input}")
  dui_run(o --db "${WORK}/library.db" --ui desktop --backend mem --view search --canvas ${SO_CANVAS} --clock fixed --stats
    --input "${WORK}/in.txt")
  set(${outvar} "${o}" PARENT_SCOPE)
endfunction()

function(so_online outvar dump)
  if(NOT "${dump}" MATCHES "online scope=([^ ]*) searches=([0-9]+) rows=([0-9]+) drawn=([0-9]+) state=([0-9]+) plays=([0-9]+) ")
    message(FATAL_ERROR "no online line in:\n${dump}")
  endif()
  set(${outvar} "${CMAKE_MATCH_1};${CMAKE_MATCH_2};${CMAKE_MATCH_3};${CMAKE_MATCH_4};${CMAKE_MATCH_5};${CMAKE_MATCH_6}" PARENT_SCOPE)
endfunction()

# Pass 1: find the Modules.pl chip by the scope=modulespl key the dump names (never by index: sources add chips).
file(REMOVE_RECURSE "${WORK}/cfg")
file(REMOVE "${WORK}/library.db")
so_run(base "wait 300\n")
if(NOT "${base}" MATCHES "online_chip [0-9]+ (-?[0-9]+) (-?[0-9]+) ([0-9]+) ([0-9]+) scope=modulespl\n")
  message(FATAL_ERROR "no modulespl online_chip on the Search page:\n${base}")
endif()
math(EXPR cx "${CMAKE_MATCH_1} + ${CMAKE_MATCH_3} / 2")
math(EXPR cy "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4} / 2")

# I814: on a fresh library the Modules.pl SOURCES row is not due. I1521b (7bff6d401) gave it a UHC sync hook, so it is syncable now.
if(NOT "${base}" MATCHES "source_sync [0-9]+ modulespl due=0 syncable=1\n")
  message(FATAL_ERROR "I814: the modulespl SOURCES row must be due=0 syncable=1:\n${base}")
endif()

# Pass 2: pick the chip, type the query, wait for the answer.
set(typed "wait 300\nmove ${cx} ${cy}\nclick ${cx} ${cy}\nwait 20\nkey c\nkey h\nkey i\nkey p\nkey enter\n")
foreach(i RANGE 1 3)
  string(APPEND typed "wait 100\n")
endforeach()
file(REMOVE_RECURSE "${WORK}/cfg")
so_run(found "${typed}")
so_online(on "${found}")
list(GET on 0 scope)
list(GET on 1 searches)
list(GET on 2 rows)
if(NOT scope STREQUAL "modulespl" OR searches LESS 1 OR NOT rows EQUAL 3)
  message(FATAL_ERROR "expected scope=modulespl searches>=1 rows=3, got '${on}':\n${found}")
endif()
if(NOT "${found}" MATCHES "online_row 0 (-?[0-9]+) (-?[0-9]+) ([0-9]+) ([0-9]+) (modulespl:[^\n]*)\n")
  message(FATAL_ERROR "no online_row 0 in:\n${found}")
endif()
math(EXPR rx "${CMAKE_MATCH_1} + 40")
math(EXPR ry "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4} / 2")
set(row_key "${CMAKE_MATCH_5}")
# I1019h: the Search page no longer offers the Modules.pl Radio entry (it lives on the Modules.pl source page).
if("${found}" MATCHES "online_radio")
  message(FATAL_ERROR "I1019h: the Search page must not draw a radio entry:\n${found}")
endif()

# Pass 2b (I1015): a pointer move onto an online row repaints it. The move must register as a hover change (hovers>=1)
# with the row as the hover box: without hover_reg the box stays 0 0 0 0 and the row's fill only follows a later redraw.
file(REMOVE_RECURSE "${WORK}/cfg")
so_run(hov "${typed}move ${rx} ${ry}\nwait 50\n")
if(NOT "${hov}" MATCHES "online_row 0 (-?[0-9]+ -?[0-9]+ -?[0-9]+ -?[0-9]+) ")
  message(FATAL_ERROR "I1015: no online_row 0 after the hover move:\n${hov}")
endif()
set(row_rect "${CMAKE_MATCH_1}")
if(NOT "${hov}" MATCHES "hover_box (-?[0-9]+ -?[0-9]+ -?[0-9]+ -?[0-9]+) fill=")
  message(FATAL_ERROR "I1015: no hover_box line:\n${hov}")
endif()
if(NOT "${CMAKE_MATCH_1}" STREQUAL "${row_rect}")
  message(FATAL_ERROR "I1015: the move onto the online row left hover_box '${CMAKE_MATCH_1}', expected the row '${row_rect}'")
endif()
dui_stat(hv "${hov}" desktop hovers)
if(hv LESS 1)
  message(FATAL_ERROR "I1015: the move onto the online row counted no hover (hovers=${hv})")
endif()

# Pass 3: double click row 0 (I1540: a single click only selects a hit, a double click plays it).
file(REMOVE_RECURSE "${WORK}/cfg")
so_run(played "${typed}move ${rx} ${ry}\ndclick ${rx} ${ry}\nwait 200\n")
so_online(on "${played}")
list(GET on 5 plays)
if(NOT plays EQUAL 1)
  message(FATAL_ERROR "a double click on the online row must play it once (plays=${plays}):\n${played}")
endif()
# I406b: a search alone pins nothing; the played hit and the context hits queued behind it (I994e PLAY_CONTEXT, as queue_insert pins) are pinned and written to the library.
if(NOT "${found}" MATCHES "online_pin pins=0 pin_rows=0\n")
  message(FATAL_ERROR "I406b: a search alone must pin nothing:\n${found}")
endif()
if(NOT "${played}" MATCHES "online_pin pins=3 pin_rows=3\n")
  message(FATAL_ERROR "I406b: playing an online hit must pin it and the two hits queued behind it (pins=3 pin_rows=3):\n${played}")
endif()
if(NOT "${played}" MATCHES "song=([^\n]*)\n" OR NOT CMAKE_MATCH_1 MATCHES "${row_key}")
  message(FATAL_ERROR "the engine must open ${row_key}, got '${CMAKE_MATCH_1}':\n${played}")
endif()

# Pass 4 (I1019f): same config dir, no chip click: the source filter is not remembered, the page opens on All sources.
so_run(again "wait 300\n")
so_online(on "${again}")
list(GET on 0 scope)
if(NOT scope STREQUAL "-")
  message(FATAL_ERROR "I1019f: the scope must not be remembered, got '${scope}' after a restart:\n${again}")
endif()

# I406b: the pinned row survived the restart: the modulespl source holds the 3 pinned songs (I994e), and this run searched nothing.
if(NOT "${again}" MATCHES "source [0-9]+ modulespl\\|[^|]*\\|[^|]*\\|[0-9]+\\|3\n")
  message(FATAL_ERROR "I406b: after a restart the modulespl source must count the 3 pinned songs:\n${again}")
endif()
if(NOT "${again}" MATCHES "online scope=- searches=0 ")
  message(FATAL_ERROR "I406b: the restart run must not search:\n${again}")
endif()

# Pass 5 (I1397, was I1019h): the Modules.pl source page has no radio button any more (Johan 2026-11-15: the station moved to the
# Radios list). The pinned song of pass 3 gives the library a modulespl sidebar row; a click on it opens the source page, whose
# kindhead line still draws the toggle and Sync slot but names no radio rectangle.
set(SO_CANVAS 2000x2200) # the Modules.pl sidebar row sits below the 1600 px player bar edge since the composer and group rows (kind 5, 6) joined the sidebar
so_run(side "wait 300\n")
if(NOT "${side}" MATCHES "sidelib_row [0-9]+ (-?[0-9]+) (-?[0-9]+) ([0-9]+) ([0-9]+) pinned=[01] open=[01] kind=7 [Mm]odules[^\n]*\n")
  message(FATAL_ERROR "I1397: no modulespl source row in the sidebar:\n${side}")
endif()
math(EXPR sx "${CMAKE_MATCH_1} + ${CMAKE_MATCH_3} / 2")
math(EXPR sy "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4} / 2")
so_run(page "wait 300\nmove ${sx} ${sy}\nclick ${sx} ${sy}\nwait 300\n")
if(NOT "${page}" MATCHES "kindhead [^\n]*source=1 [^\n]*sync=")
  message(FATAL_ERROR "I1397: the modulespl source page did not open:\n${page}")
endif()
if("${page}" MATCHES "kindhead [^\n]*radio=" OR "${page}" MATCHES "Modules\\.pl Radio")
  message(FATAL_ERROR "I1397: the modulespl source page must have no radio button:\n${page}")
endif()
