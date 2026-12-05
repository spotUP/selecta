# dui-song-menu-clear-queue (ledger CLEAR-QUEUE-MENU-8C4F, Johan 2026-12-05: "a clear queue function that clears all songs in the queue in the context menu").
#   -DSELECTA -DSONGS -DWORK
#   A queue row's song menu offers Clear Queue (just before Rate); picking it sends QUEUE_CLEAR. With a.mod-d.mod queued the queue
#   starts at 4 rows; right-click row 1 and pick the item at index count-2 (Play, Play Next, Add to Queue, Add to Playlist, Remove
#   from Queue, Clear Queue, Rate): index 5, 24 px apart.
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
if(NOT "${geo}" MATCHES "row 1 ([0-9]+) ([0-9]+) ([0-9]+) ([0-9]+)")
  message(FATAL_ERROR "no queue row 1 rectangle in:\n${geo}")
endif()
math(EXPR rx "${CMAKE_MATCH_1} + 20")
math(EXPR ry "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4} / 2")
if(NOT "${geo}" MATCHES "queue draws [0-9]+ rows 4 ")
  message(FATAL_ERROR "the queue does not start with 4 rows:\n${geo}")
endif()

math(EXPR ix "${rx} + 10")
math(EXPR iy "${ry} + 5 * 24 + 12")
file(REMOVE "${WORK}/q.db" "${WORK}/q.db-wal" "${WORK}/q.db-shm")
q_run(A "wait 2\nmove ${rx} ${ry}\nrclick ${rx} ${ry}\nwait 1\nclick ${ix} ${iy}\nwait 3\n")
if(NOT "${A}" MATCHES "queue=0 ")
  message(FATAL_ERROR "Clear Queue left songs in the queue:\n${A}")
endif()
message(STATUS "song_menu_clear_queue_ok")
