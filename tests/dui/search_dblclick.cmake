# dui-search-dblclick (I714): a double-click on a Search result song row plays that song, through the real shell and the scripted
# --input feeder (`dclick x y`). -DSELECTA -DSONGS -DWORK -DNETWORK=<net fixture work dir>
# A scanned library holds one song, banana.mod. Typing `/banana` Enter lists it under Songs; the dump line `searchrow` is the
# registered song row's rectangle. A single click must not play it (engine song stays empty, row_plays 0); the double-click
# plays it through desk_play_path: the engine's `song` path is the row's file, row_plays 1 and double_clicks 1 (sentinels that
# song_row_dblclick ran). The Songs page double-click is covered by dui-mouse; the lists that already play on the first click
# (playlist, kind pages, Library, Home tiles) are not routed through this handler.
get_filename_component(HERE "${CMAKE_CURRENT_LIST_FILE}" DIRECTORY)
include("${HERE}/dui_run.cmake")
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}/songs")
configure_file("${SONGS}/selecta-test.mod" "${WORK}/songs/banana.mod" COPYONLY)
dui_offline_net("${NETWORK}") # CTFIX-D4F7: the typed query fans out to the online sources; fixture + fake helpers, no live net

function(sd_run outvar input)
  file(REMOVE_RECURSE "${WORK}/cfg")
  file(REMOVE "${WORK}/library.db")
  file(WRITE "${WORK}/in.txt" "${input}")
  dui_run(o --db "${WORK}/library.db" --ui desktop --backend mem --view library --canvas 1280x800 --clock fixed --stats
    --exec "LIBRARY_SCAN ${WORK}/songs" --input "${WORK}/in.txt")
  set(${outvar} "${o}" PARENT_SCOPE)
endfunction()

set(typed "wait 5\nkey /\nkey b\nkey a\nkey n\nkey a\nkey n\nkey a\nkey enter\nwait 600\nexec VIEW_CURSOR +0\nwait 5\n")
sd_run(base "${typed}")
if(NOT "${base}" MATCHES "searchrow 0 (-?[0-9]+) (-?[0-9]+) ([0-9]+) ([0-9]+) key=([^\n]*banana.mod)\n")
  message(FATAL_ERROR "no searchrow for banana.mod in:\n${base}")
endif()
math(EXPR x "${CMAKE_MATCH_1} + 40")
math(EXPR y "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4} / 2")
string(REGEX REPLACE "^local:" "" row_key "${CMAKE_MATCH_5}")

sd_run(single "${typed}move ${x} ${y}\nclick ${x} ${y}\nwait 20\n")
dui_stat(sp "${single}" desktop row_plays)
if(NOT sp EQUAL 0 OR single MATCHES "song=[^\n]*banana.mod")
  message(FATAL_ERROR "a single click on a Search song row must not play it (row_plays ${sp}):\n${single}")
endif()
# I1541: the single click selects the row instead (the selection set holds it; select_pointer marks the frame dirty so the tint shows)
if(NOT "${single}" MATCHES "select count=1 ")
  message(FATAL_ERROR "a single click on a Search song row must select it (select count=1):\n${single}")
endif()

sd_run(dbl "${typed}move ${x} ${y}\ndclick ${x} ${y}\nwait 20\n")
if(NOT "${dbl}" MATCHES "song=([^\n]*)\n" OR NOT CMAKE_MATCH_1 STREQUAL "${row_key}")
  message(FATAL_ERROR "double-click on the Search row must open ${row_key}, got '${CMAKE_MATCH_1}':\n${dbl}")
endif()
dui_stat(dc "${dbl}" desktop double_clicks)
dui_stat(rp "${dbl}" desktop row_plays)
dui_stat(ps "${dbl}" desktop play_state)
if(NOT dc EQUAL 1 OR NOT rp EQUAL 1 OR NOT ps EQUAL 1)
  message(FATAL_ERROR "double_clicks=${dc} row_plays=${rp} play_state=${ps}, expected 1 1 1")
endif()

# I1011: the Search result row under the pointer takes the same hover fill every song list uses (list_row_fill): after a move onto the
# banana.mod row the dump line `searchhover fill=` is the surface-hover token (34343e).
sd_run(hov "${typed}move ${x} ${y}\nwait 100\n")
if(NOT "${hov}" MATCHES "searchhover fill=([0-9a-f]+)\n")
  message(FATAL_ERROR "no searchhover line in:\n${hov}")
endif()
if(NOT CMAKE_MATCH_1 MATCHES "34343e$")
  message(FATAL_ERROR "the Search row under the pointer has no hover fill (searchhover fill=${CMAKE_MATCH_1}):\n${hov}")
endif()

# I1542: the hovered row shows its action icons (play, like, add to queue, add to playlist) left of its "..."; the dump lines
# `rowact <k> x y w h` are their rects. A click on the add-to-queue icon (k 2) sends QUEUE_ADD, the song menu's Add to Queue: the
# engine queue grows by 1, the icon click is counted and the song does not start playing (an icon click is not a row click).
if(NOT "${hov}" MATCHES "rowact 2 (-?[0-9]+) (-?[0-9]+) ([0-9]+) ([0-9]+)\n")
  message(FATAL_ERROR "the hovered Search row shows no add-to-queue icon (no rowact 2 line):\n${hov}")
endif()
math(EXPR qx "${CMAKE_MATCH_1} + ${CMAKE_MATCH_3} / 2")
math(EXPR qy "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4} / 2")
if(NOT "${hov}" MATCHES "playlist_entries=([0-9]+)")
  message(FATAL_ERROR "no playlist_entries in:\n${hov}")
endif()
set(q0 "${CMAKE_MATCH_1}")
sd_run(queued "${typed}move ${x} ${y}\nwait 5\nmove ${qx} ${qy}\nwait 5\nclick ${qx} ${qy}\nwait 20\n")
if(NOT "${queued}" MATCHES "rowacts drawn=[0-9]+ clicks=([0-9]+)\n" OR NOT CMAKE_MATCH_1 EQUAL 1)
  message(FATAL_ERROR "the add-to-queue icon click was not taken (rowacts clicks=${CMAKE_MATCH_1}):\n${queued}")
endif()
if(NOT "${queued}" MATCHES "playlist_entries=([0-9]+)")
  message(FATAL_ERROR "no playlist_entries in:\n${queued}")
endif()
math(EXPR grew "${CMAKE_MATCH_1} - ${q0}")
if(NOT grew EQUAL 1 OR queued MATCHES "song=[^\n]*banana.mod")
  message(FATAL_ERROR "the add-to-queue icon must grow the queue by 1 without playing (grew ${grew}):\n${queued}")
endif()

# I1542: the like icon (k 1) is a 5 star rating (RATE 5 <key>, the song menu's Rate step at 5). The test runs logged out, and since
# 98742e138 (Johan 2026-11-30) every vote locks while logged out, local songs too (vote_locked): the icon click is counted and
# opens the login (login_opens=1), no rating is sent (no "Rated" toast), the queue does not grow and the song does not start.
if(NOT "${hov}" MATCHES "rowact 1 (-?[0-9]+) (-?[0-9]+) ([0-9]+) ([0-9]+)\n")
  message(FATAL_ERROR "the hovered Search row shows no like icon (no rowact 1 line):\n${hov}")
endif()
math(EXPR lx "${CMAKE_MATCH_1} + ${CMAKE_MATCH_3} / 2")
math(EXPR ly "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4} / 2")
sd_run(liked "${typed}move ${x} ${y}\nwait 5\nmove ${lx} ${ly}\nwait 5\nclick ${lx} ${ly}\nwait 20\n")
if(NOT "${liked}" MATCHES "rowacts drawn=[0-9]+ clicks=([0-9]+)\n" OR NOT CMAKE_MATCH_1 EQUAL 1)
  message(FATAL_ERROR "the like icon click was not taken (rowacts clicks=${CMAKE_MATCH_1}):\n${liked}")
endif()
if(NOT "${liked}" MATCHES "login_opens=1\n" OR "${liked}" MATCHES "toast_text Rated")
  message(FATAL_ERROR "logged out, the like icon must open the login and rate nothing (want login_opens=1, no 'Rated' toast):\n${liked}")
endif()
if(NOT "${liked}" MATCHES "playlist_entries=([0-9]+)" OR NOT CMAKE_MATCH_1 EQUAL q0 OR liked MATCHES "song=[^\n]*banana.mod")
  message(FATAL_ERROR "the like icon must not queue or play:\n${liked}")
endif()
