# dui-mouse (DUI-P3-2): the mouse in the desktop songs view, through the real shell and the scripted --input feeder.
#   -DSELECTA -DSONGS -DWORK
# Three copies of the test module are queued as banana, apple and cherry. At 1280x800, scale 1: the rows of the songs
# list start at y=110 (32 high), the title column header is at y=84, the Queue drop target (shown while a row is held, I448) is at (792..952, 96..128).
# 1. A double-click on row 0 starts that song: the engine's `song` path equals the row's path.
# 2. Dragging row 1 onto the Queue target adds one entry (3 queued, 4 after).
# 3. A header click sorts ascending (apple first), a second one descending (cherry first), as the plan states.
# 4. Moving over a row counts a hover and a secondary click opens the context menu.
# Every stat is a sentinel that the pointer code ran: the counters rise only through sel_uim_hit and desk_pointer.
get_filename_component(HERE "${CMAKE_CURRENT_LIST_FILE}" DIRECTORY)
include("${HERE}/dui_run.cmake")
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
foreach(n banana apple cherry)
  configure_file("${SONGS}/selecta-test.mod" "${WORK}/${n}.mod" COPYONLY)
endforeach()

function(mouse_run outvar input)
  file(REMOVE_RECURSE "${WORK}/cfg")
  file(WRITE "${WORK}/in.txt" "${input}")
  dui_run(o --ui desktop --backend mem --view songs --canvas 1280x800 --clock fixed --stats
    --exec "QUEUE_ADD ${WORK}/banana.mod" --exec "QUEUE_ADD ${WORK}/apple.mod" --exec "QUEUE_ADD ${WORK}/cherry.mod"
    --input "${WORK}/in.txt")
  set(${outvar} "${o}" PARENT_SCOPE)
endfunction()

function(expect out key want)
  if(key STREQUAL "playlist_entries") # a top-level line, not in the ui_stats line
    if(NOT "${out}" MATCHES "playlist_entries=([0-9]+)")
      message(FATAL_ERROR "no playlist_entries in:\n${out}")
    endif()
    set(got "${CMAKE_MATCH_1}")
  else()
    dui_stat(got "${out}" desktop ${key})
  endif()
  if(NOT got EQUAL want)
    message(FATAL_ERROR "${key}=${got}, expected ${want} in:\n${out}")
  endif()
endfunction()

# Baseline: no pointer input.
mouse_run(base "move 5 5\n")
expect("${base}" playlist_entries 3)

# I1079d: the songs table columns come from sel_uim_cols_split (design 2026-11-05-I1079 section 3.1): the splitter ran, Title, Format and
# Rating (I1388L) tile the row left to right with no gap or overlap, and the hover action strip (I1542) keeps the row's right end.
if(NOT "${base}" MATCHES "songscols_calls ([0-9]+)\nsongscols row_w=([0-9]+) title=([0-9]+):([0-9]+) format=([0-9]+):([0-9]+) rating=([0-9]+):([0-9]+) strip=([0-9]+)")
  message(FATAL_ERROR "no songscols lines in:\n${base}")
endif()
if(CMAKE_MATCH_1 LESS 1)
  message(FATAL_ERROR "the songs table never ran sel_uim_cols_split (songscols_calls ${CMAKE_MATCH_1})")
endif()
set(sc_rw ${CMAKE_MATCH_2})
set(sc_tx ${CMAKE_MATCH_3})
set(sc_tw ${CMAKE_MATCH_4})
set(sc_fx ${CMAKE_MATCH_5})
set(sc_fw ${CMAKE_MATCH_6})
set(sc_rx ${CMAKE_MATCH_7})
set(sc_rtw ${CMAKE_MATCH_8})
set(sc_sw ${CMAKE_MATCH_9})
math(EXPR sc_tsum "${sc_tx} + ${sc_tw}")
math(EXPR sc_fsum "${sc_fx} + ${sc_fw}")
math(EXPR sc_end "${sc_rx} + ${sc_rtw} + ${sc_sw}")
if(NOT sc_tx EQUAL 0 OR NOT sc_fx EQUAL sc_tsum OR NOT sc_rx EQUAL sc_fsum OR NOT sc_end EQUAL sc_rw OR sc_fw LESS 1 OR sc_rtw LESS 1 OR sc_sw LESS 1)
  message(FATAL_ERROR "songs columns do not tile the row: row_w=${sc_rw} title=${sc_tx}:${sc_tw} format=${sc_fx}:${sc_fw} rating=${sc_rx}:${sc_rtw} strip=${sc_sw}")
endif()

# I448: the drop targets sit inside the songs content and never touch the rail (logo and Home row).
if(NOT "${base}" MATCHES "rail (-?[0-9]+) (-?[0-9]+) ([0-9]+) ([0-9]+)")
  message(FATAL_ERROR "no rail line in:\n${base}")
endif()
math(EXPR rail_r "${CMAKE_MATCH_1} + ${CMAKE_MATCH_3}")
string(REGEX MATCHALL "songs_target [0-9]+ -?[0-9]+" targets "${base}")
if(NOT targets)
  message(FATAL_ERROR "no songs_target lines in:\n${base}")
endif()
foreach(t ${targets})
  string(REGEX REPLACE "^songs_target [0-9]+ " "" tx "${t}")
  if(tx LESS rail_r)
    message(FATAL_ERROR "a songs drop target starts at x=${tx}, inside the rail (right edge ${rail_r})")
  endif()
endforeach()

# 1. Double-click on row 0 plays it.
mouse_run(dbl "dclick 600 166\n")
if(NOT dbl MATCHES "song=([^\n]*)\n")
  message(FATAL_ERROR "no song line in:\n${dbl}")
endif()
if(NOT CMAKE_MATCH_1 STREQUAL "${WORK}/banana.mod")
  message(FATAL_ERROR "double-click played '${CMAKE_MATCH_1}', expected ${WORK}/banana.mod")
endif()
expect("${dbl}" double_clicks 1)
expect("${dbl}" row_plays 1)
expect("${dbl}" play_state 1)

# 2. Drag a row to the queue.
mouse_run(drag "drag 600 198 870 166\n")
expect("${drag}" drags 1)
expect("${drag}" playlist_entries 4)

# 3. Header click on the Format column (row x 302..450; it was 592..740 before the Rating column and hover strip, 2afda1d0c): ascending, then descending.
mouse_run(asc "click 380 140\n")
expect("${asc}" sorts 1)
expect("${asc}" sort_dir 1)
expect("${asc}" top_row 2)
mouse_run(desc "click 380 140\nclick 380 140\n")
expect("${desc}" sorts 2)
expect("${desc}" sort_dir 2)
expect("${desc}" top_row 3)

# 4. Hover and context menu.
mouse_run(menu "move 600 166\nrclick 600 198\n")
expect("${menu}" hovers 2) # the move, then the menu opening under the pointer picks its item (I874)
expect("${menu}" menus 1)
