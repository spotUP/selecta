# dui-song-menu (DUI-P3-16, I305): one song menu serves every page that shows a song row.
#   -DSELECTA -DSONGS -DWORK
#   Violated invariant: a song row anywhere offers Play, Play Next, Add to Queue and Add to Playlist. Rows register with the one
#   shared registry while they draw (song_row_reg); right-click opens the one menu (song_menu_open). Three songs are scanned,
#   the Composers drilldown shows them, a right-click on song row 2 opens the menu with its 4 items (no Remove: not a queue
#   row), Add to Queue grows the engine queue by 1 and the sentinel counts the open and the pick.
#   I631: Add to Playlist on the Library page lists the saved playlists and adds the song to the one picked.
get_filename_component(HERE "${CMAKE_CURRENT_LIST_FILE}" DIRECTORY)
include("${HERE}/dui_run.cmake")
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}/songs")
foreach(n a b c)
  file(COPY_FILE "${SONGS}/selecta-test.mod" "${WORK}/songs/${n}.mod")
endforeach()
set(db "${WORK}/library.db")

function(expect_eq what got want)
  if(NOT "${got}" STREQUAL "${want}")
    message(FATAL_ERROR "${what}: got ${got}, want ${want}")
  endif()
endfunction()

set(SM_CANVAS 900x600)
function(sm_run outvar input)
  file(REMOVE_RECURSE "${WORK}/cfg")
  file(WRITE "${WORK}/in.txt" "${input}")
  dui_run(o --db "${db}" --ui desktop --backend mem --view library --canvas ${SM_CANVAS} --clock fixed --stats --input "${WORK}/in.txt")
  set(${outvar} "${o}" PARENT_SCOPE)
endfunction()

function(sm_field outvar out name)
  if(NOT "${out}" MATCHES "song_menu [^\n]*${name}=([0-9]+)")
    message(FATAL_ERROR "no song_menu ${name} in:\n${out}")
  endif()
  set(${outvar} "${CMAKE_MATCH_1}" PARENT_SCOPE)
endfunction()

set(scan "wait 1\nexec LIBRARY_SCAN ${WORK}/songs\nwait 4\n")
sm_run(list "${scan}")
# I678i: the Library page is retired; the composer's collection page opens from its Browse page tile.
sm_run(browse "${scan}topbar 2\nwait 3\n")
dui_browse_composer_input(drill "${scan}" "${browse}")
sm_run(drilled "${drill}")
string(REPLACE "${scan}" "" open_composer "${drill}") # the steps after the scan: topbar 2, wait, browse <tile>, wait
# I678f: the composer opens its collection page (no drilldown). Its songs are drawn as `plsong <i> x y w h` lines; song 1 is the second.
if(NOT "${drilled}" MATCHES "plsong 1 ([0-9]+) ([0-9]+) ([0-9]+) ([0-9]+) ")
  message(FATAL_ERROR "no song row rectangle on the composer page:\n${drilled}")
endif()
math(EXPR sx "${CMAKE_MATCH_1} + 20")
math(EXPR sy "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4} / 2")
sm_field(opens0 "${drilled}" opens)
string(REGEX MATCHALL "plsong [0-9]+ " plsongs "${drilled}")
list(LENGTH plsongs rows)
if(rows LESS 3)
  message(FATAL_ERROR "the composer page drew ${rows} song rows, expected 3:\n${drilled}")
endif()

# Right-click on row 2: the menu is open with its 8 items: the 5 shared ones, Add / Remove Online Link on a local file row (I285n2i)
# and Rate last (I1388L).
sm_run(opened "${drill}move ${sx} ${sy}\nrclick ${sx} ${sy}\nwait 1\n")
sm_field(open1 "${opened}" open)
sm_field(items "${opened}" items)
sm_field(opens1 "${opened}" opens)
if(NOT open1 EQUAL 1 OR NOT items EQUAL 8 OR NOT opens1 EQUAL 1)
  message(FATAL_ERROR "right-click opened open=${open1} items=${items} opens=${opens1}, expected 1/8/1:\n${opened}")
endif()

# I874: the menu item under the pointer draws highlighted (the one hover path: hover_weight on the item box). The menu opens under
# the pointer, so item 0 is lit straight after the right-click with no motion; moving over item 2 lights item 2 and not item 1.
if(NOT "${opened}" MATCHES "smenu_lit (-?[0-9]+)\n")
  message(FATAL_ERROR "no smenu_lit line in:\n${opened}")
endif()
expect_eq("lit item right after the right-click" "${CMAKE_MATCH_1}" 0)
if(NOT "${opened}" MATCHES "smenu ([0-9]+) ([0-9]+) ([0-9]+) ([0-9]+)\n")
  message(FATAL_ERROR "no smenu line in:\n${opened}")
endif()
math(EXPR ih "${CMAKE_MATCH_4} / ${items}")
math(EXPR hx "${CMAKE_MATCH_1} + 10")
math(EXPR hy2 "${CMAKE_MATCH_2} + 2 * ${ih} + ${ih} / 2")
sm_run(hov2 "${drill}move ${sx} ${sy}\nrclick ${sx} ${sy}\nmove ${hx} ${hy2}\nwait 1\n")
if(NOT "${hov2}" MATCHES "smenu_lit (-?[0-9]+)\n")
  message(FATAL_ERROR "no smenu_lit line in:\n${hov2}")
endif()
expect_eq("lit item with the pointer on item 2" "${CMAKE_MATCH_1}" 2)

# Add to Queue is the third item: the engine queue grows by 1.
math(EXPR qx "${sx} + 10")
math(EXPR qy "${sy} + 2 * 24 + 12")
sm_run(queued "${drill}move ${sx} ${sy}\nrclick ${sx} ${sy}\nclick ${qx} ${qy}\nwait 1\n")
sm_field(picks "${queued}" picks)
expect_eq("song menu picks" "${picks}" 1)
if(NOT "${opened}" MATCHES "playlist_entries=([0-9]+)")
  message(FATAL_ERROR "no playlist_entries in:\n${opened}")
endif()
set(q0 "${CMAKE_MATCH_1}")
if(NOT "${queued}" MATCHES "playlist_entries=([0-9]+)")
  message(FATAL_ERROR "no playlist_entries in:\n${queued}")
endif()
math(EXPR grew "${CMAKE_MATCH_1} - ${q0}")
expect_eq("engine queue growth after Add to Queue" "${grew}" 1)

# I631: Add to Playlist lists the saved playlists from the library on every page, not only while the Folders view is open.
#   Violated invariant: the playlist step reads the same saved playlists as the sidebar (sel_engine_library_items, playlists only).
#   It read the current view's rows, so on the Library page it showed "No playlists" and its click added nothing.
# Item 4 (Add to Playlist) opens the playlist step at the same anchor; its first item is the playlist made before.
math(EXPR px "${sx} + 10")
math(EXPR py "${sy} + 3 * 24 + 12")
math(EXPR fy "${sy} + 24 + 12") # I632: item 0 is New Playlist..., the first saved playlist is item 1
sm_run(added "${scan}exec PLAYLIST_CREATE alpha\nwait 1\n${open_composer}move ${sx} ${sy}\nrclick ${sx} ${sy}\nclick ${px} ${py}\nwait 1\nclick ${px} ${fy}\nwait 1\n")
sm_field(adds "${added}" playlist_adds)
expect_eq("Add to Playlist adds to the saved playlist from the Library page" "${adds}" 1)

# I611 regression: Add to Playlist lists every saved playlist, not the sidebar's filtered list.
#   Violated invariant: the song menu's playlist step reads the saved playlists (sel_engine_library_items, playlists only), never the
#   sidebar's list (side_items), which the Your Library filter field, the chips and the sort narrow. It called side_lib_reload, which
#   applies the filter: with a filter that matches nothing the step showed "No playlists". The wide canvas shows the sidebar tools row.
set(SM_CANVAS 1280x800)
# alpha exists from the I631 check above; beta and gamma are made once here, so the library holds three.
sm_run(made "${scan}exec PLAYLIST_CREATE beta\nexec PLAYLIST_CREATE gamma\nwait 2\n")
set(mk "${scan}")
sm_run(wide "${mk}")
if(NOT "${wide}" MATCHES "sidetools_rect mag ([0-9]+) ([0-9]+) ([0-9]+) ([0-9]+)")
  message(FATAL_ERROR "no sidetools_rect in:\n${wide}")
endif()
math(EXPR fmx "${CMAKE_MATCH_1} + ${CMAKE_MATCH_3} / 2")
math(EXPR fmy "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4} / 2")
# I678i: the composer page opens from its Browse page tile (the Library page is retired).
sm_run(widebrowse "${mk}topbar 2\nwait 3\n")
dui_browse_composer_input(widedrill_input "${mk}" "${widebrowse}")
string(REPLACE "${mk}" "" wide_open "${widedrill_input}")
sm_run(widedrill "${widedrill_input}")
if(NOT "${widedrill}" MATCHES "plsong 1 ([0-9]+) ([0-9]+) ([0-9]+) ([0-9]+) ")
  message(FATAL_ERROR "no song row rectangle in the wide composer page dump:\n${widedrill}")
endif()
math(EXPR wsx "${CMAKE_MATCH_1} + 20")
math(EXPR wsy "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4} / 2")
math(EXPR wpx "${wsx} + 10")
math(EXPR wpy "${wsy} + 3 * 24 + 12")
# I902: the filter text must match no sidebar row of any kind. The sidebar lists sources too (I678b, I790), so the old single "z"
#   matched the ZX-Art source row; "qzj" is a substring of no source, playlist or song name.
# I989e: the sidebar filter also narrows the Browse page tiles (the composer tile vanishes), so the composer page is opened first and the filter typed on it.
sm_run(filtered "${mk}${wide_open}click ${fmx} ${fmy}\nwait 50\nkey q\nkey z\nkey j\nwait 50\nmove ${wsx} ${wsy}\nrclick ${wsx} ${wsy}\nclick ${wpx} ${wpy}\nwait 1\n")
if(NOT "${filtered}" MATCHES "smenu_pl step=([0-9]+) playlists=([0-9]+) sidebar_rows=([0-9]+)")
  message(FATAL_ERROR "the playlist step never opened:\n${filtered}")
endif()
expect_eq("the playlist step is open" "${CMAKE_MATCH_1}" 1)
expect_eq("the sidebar filter matches no playlist" "${CMAKE_MATCH_3}" 0)
expect_eq("Add to Playlist lists all three playlists while the sidebar filter hides them" "${CMAKE_MATCH_2}" 3)
