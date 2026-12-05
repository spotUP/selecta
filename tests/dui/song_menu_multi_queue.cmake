# dui-song-menu-multi-queue (ledger MULTI-QUEUE-8C4F, Johan 2026-12-05 Mac: "i selected multiple files and right clicked and selected
#   add to queue but only one got added"; label select-lists, a case of the multi-select plan 2026-10-28-multi-select).
#   -DSELECTA -DSONGS -DWORK
#   Violated invariant: a song menu opened on a selection acts on the whole selection. Add to Queue and Play Next sent
#   QUEUE_ADD / QUEUE_PLAY_NEXT for the right-clicked song only; Add to Playlist already sent the selection (SONGS_PLAYLIST_ADD).
#   With a.mod-d.mod queued, select rows 0-2 (Shift click), right-click row 1, Add to Queue: the queue grows from 4 to 7 rows.
get_filename_component(HERE "${CMAKE_CURRENT_LIST_FILE}" DIRECTORY)
include("${HERE}/dui_run.cmake")
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}/songs")
foreach(n a b c d)
  file(COPY_FILE "${SONGS}/selecta-test.mod" "${WORK}/songs/${n}.mod")
endforeach()
set(execs)
foreach(n a b c d)
  list(APPEND execs --exec "QUEUE_ADD ${WORK}/songs/${n}.mod")
endforeach()

function(q_run outvar input)
  file(REMOVE_RECURSE "${WORK}/cfg")
  file(WRITE "${WORK}/in.txt" "${input}")
  dui_run(o --start-dir "${WORK}/songs" --db "${WORK}/q.db" --ui desktop --backend mem --view queue --canvas 1280x800 --clock fixed --stats
          ${execs} --input "${WORK}/in.txt")
  set(${outvar} "${o}" PARENT_SCOPE)
endfunction()

q_run(geo "wait 2\n")
foreach(k 0 1 2)
  if(NOT "${geo}" MATCHES "row ${k} ([0-9]+) ([0-9]+) ([0-9]+) ([0-9]+)")
    message(FATAL_ERROR "no queue row ${k} rectangle in:\n${geo}")
  endif()
  math(EXPR rx${k} "${CMAKE_MATCH_1} + 20")
  math(EXPR ry${k} "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4} / 2")
endforeach()
if(NOT "${geo}" MATCHES "queue draws [0-9]+ rows 4 ")
  message(FATAL_ERROR "the queue does not start with 4 rows:\n${geo}")
endif()

# Menu items sit 24 px apart from the click point: item 2 is Add to Queue.
math(EXPR ix "${rx1} + 10")
math(EXPR iy "${ry1} + 2 * 24 + 12")
file(REMOVE "${WORK}/q.db" "${WORK}/q.db-wal" "${WORK}/q.db-shm")
q_run(A "wait 2\nclick ${rx0} ${ry0}\nclick ${rx2} ${ry2} 1 shift\nmove ${rx1} ${ry1}\nrclick ${rx1} ${ry1}\nwait 1\nclick ${ix} ${iy}\nwait 3\n")
if(NOT "${A}" MATCHES "song_menu_multi n=3 ")
  message(FATAL_ERROR "the menu did not open on the 3-song selection:\n${A}")
endif()
if(NOT "${A}" MATCHES "Added 3 songs to queue")
  message(FATAL_ERROR "no toast 'Added 3 songs to queue' in:\n${A}")
endif()
if(NOT "${A}" MATCHES "queue draws [0-9]+ rows ([0-9]+) ")
  message(FATAL_ERROR "no queue line in:\n${A}")
endif()
if(NOT "${CMAKE_MATCH_1}" EQUAL 7)
  message(FATAL_ERROR "queue rows after Add to Queue on 3 selected: got ${CMAKE_MATCH_1}, expected 7")
endif()
message(STATUS "song_menu_multi_queue_ok")
