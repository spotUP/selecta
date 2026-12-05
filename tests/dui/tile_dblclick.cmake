# dui-tile-dblclick (I1541b): the Grid and Cover Flow song tiles take the list's mouse and Enter (I1541), through the real shell and
# the scripted --input feeder. -DSELECTA -DSONGS -DWORK
# Four songs are queued (banana, apple, cherry, dates) and the Queue switched to Grid; the dump lines `gridtile <i> x y w h` are
# the drawn tile rects and `tilecur` the selected tile (d->col_cur, the Enter target).
# 1. A single click on tile 2 selects it (tilecur 2) and plays nothing (row_plays 0, no cherry in the engine song).
# 2. A double click on tile 2 plays cherry in the Queue context: song=cherry.mod, row_plays 1, double_clicks 1.
# 3. A click on tile 1 then Enter plays apple.
# 4. Cover Flow: a double click on the front cover (dump `flow cover`) plays the first song, banana.
get_filename_component(HERE "${CMAKE_CURRENT_LIST_FILE}" DIRECTORY)
include("${HERE}/dui_run.cmake")
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
foreach(n banana apple cherry dates)
  configure_file("${SONGS}/selecta-test.mod" "${WORK}/${n}.mod" COPYONLY)
endforeach()
set(adds --exec "QUEUE_ADD ${WORK}/banana.mod" --exec "QUEUE_ADD ${WORK}/apple.mod" --exec "QUEUE_ADD ${WORK}/cherry.mod"
  --exec "QUEUE_ADD ${WORK}/dates.mod")

function(td_run outvar input)
  file(REMOVE_RECURSE "${WORK}/cfg")
  file(WRITE "${WORK}/in.txt" "${input}")
  dui_run(o --ui desktop --backend mem --view queue --canvas 1280x800 --clock fixed --stats ${adds} --input "${WORK}/in.txt")
  set(${outvar} "${o}" PARENT_SCOPE)
endfunction()

function(centre_of outvar dump key idx)
  if(NOT "${dump}" MATCHES "${key} ${idx} (-?[0-9]+) (-?[0-9]+) ([0-9]+) ([0-9]+)")
    message(FATAL_ERROR "no ${key} ${idx} geometry in:\n${dump}")
  endif()
  math(EXPR cx "${CMAKE_MATCH_1} + ${CMAKE_MATCH_3} / 2")
  math(EXPR cy "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4} / 2")
  set(${outvar} "${cx} ${cy}" PARENT_SCOPE)
endfunction()

td_run(base "wait 100\n")
centre_of(vgrid "${base}" qview 0)
centre_of(vflow "${base}" qview 1)
set(grid "click ${vgrid}\nwait 100\n")
td_run(g "${grid}")
if(NOT "${g}" MATCHES "qviews view=1 tiles=4\n")
  message(FATAL_ERROR "Grid on the Queue must draw its 4 songs as tiles in:\n${g}")
endif()
centre_of(t1 "${g}" gridtile 1)
centre_of(t2 "${g}" gridtile 2)

td_run(single "${grid}click ${t2}\nwait 20\n")
dui_stat(sp "${single}" desktop row_plays)
if(NOT "${single}" MATCHES "tilecur 2\n" OR NOT sp EQUAL 0 OR single MATCHES "song=[^\n]*cherry.mod")
  message(FATAL_ERROR "a single click on Grid tile 2 must select it (tilecur 2) and play nothing (row_plays ${sp}):\n${single}")
endif()

td_run(dbl "${grid}dclick ${t2}\nwait 20\n")
dui_stat(dc "${dbl}" desktop double_clicks)
dui_stat(rp "${dbl}" desktop row_plays)
if(NOT "${dbl}" MATCHES "song=[^\n]*cherry.mod\n" OR NOT dc EQUAL 1 OR NOT rp EQUAL 1)
  message(FATAL_ERROR "a double click on Grid tile 2 must play cherry (double_clicks=${dc} row_plays=${rp}):\n${dbl}")
endif()

td_run(ent "${grid}click ${t1}\nwait 20\nkey enter\nwait 20\n")
if(NOT "${ent}" MATCHES "tilecur 1\n" OR NOT "${ent}" MATCHES "song=[^\n]*apple.mod\n")
  message(FATAL_ERROR "Enter after a click on Grid tile 1 must play apple:\n${ent}")
endif()

td_run(f "click ${vflow}\nwait 100\n")
if(NOT "${f}" MATCHES "qviews view=2 tiles=4\n" OR NOT "${f}" MATCHES "flow cover (-?[0-9]+) (-?[0-9]+) ([1-9][0-9]*) ([1-9][0-9]*) area")
  message(FATAL_ERROR "the Cover Flow chooser segment must show the 4 songs as a flow with a drawn front cover:\n${f}")
endif()
math(EXPR fx "${CMAKE_MATCH_1} + ${CMAKE_MATCH_3} / 2")
math(EXPR fy "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4} / 2")
td_run(fd "click ${vflow}\nwait 100\ndclick ${fx} ${fy}\nwait 20\n")
if(NOT "${fd}" MATCHES "song=[^\n]*banana.mod\n")
  message(FATAL_ERROR "a double click on the front Cover Flow cover must play banana:\n${fd}")
endif()
