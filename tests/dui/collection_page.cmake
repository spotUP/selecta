# dui-collection-page (I678e): a playlist opens as a collection page (PG_COLLECTION, design doc 2026-10-29 section 7) through the real
# desktop UI entry. -DSELECTA -DSONGS -DWORK
# Canvas 1280x1000 for sections 1-4 (COLLPAGE-8C4F): since the Genres chip (I1392h) the kind chips wrap to five lines and an 800-high
# sidebar shows four library rows, so beta and gamma lay under the player bar and their clicks opened Now Playing.
# Fixture fixture_library.sql: albums 1 to 3 have 4x4 covers, album 4 none. Playlists: alpha = Main Theme (album 2), Intro (album 1),
# Bass Line (album 1); beta = Intro first (album 1); gamma = Cafe Del Mar first (album 4, no cover).
# The dump prints `collection kind= opens= dominants= cover= color= top= sort= q=[] shown= of= search= sortbtn=x,y,w,h find=x,y,w,h` and
# `plsong <i> ... title=` per drawn row.
# 1. A click on the alpha sidebar row sends COLLECTION_OPEN: opens=1 (the engine sentinel), page=collection, dominants=1 (computed once),
#    cover=1, 3 rows in playlist order.
# 2. The header colour comes from the cover: alpha (album 2 cover) and beta (album 1 cover) differ, gamma (no cover) has cover=0 and
#    the accent colour.
# 3. The sort button cycles Custom Order -> Title: Bass Line, Intro, Main Theme.
# 3b. views= and orders= (engine sentinels) and eshown= (pg->shown) move with the sort and the search (I994d5).
# 4. The search field filters: typing "intro" leaves the one row Intro (shown=1 of=3); Backspace x5 shows all three again.
get_filename_component(HERE "${CMAKE_CURRENT_LIST_FILE}" DIRECTORY)
include("${HERE}/dui_run.cmake")
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
find_program(SQLITE3 sqlite3)
if(NOT SQLITE3)
  message(FATAL_ERROR "dui-collection-page needs the sqlite3 command line tool to load the fixture library")
endif()
set(db "${WORK}/lib.db")
dui_run(init --ui desktop --backend mem --view home --canvas 1280x1000 --clock fixed --stats --db "${db}")
execute_process(COMMAND "${SQLITE3}" -cmd "PRAGMA trusted_schema=ON" "${db}" INPUT_FILE "${HERE}/fixture_library.sql"
  RESULT_VARIABLE rc ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "loading the fixture failed: ${err}")
endif()

# The fixture keys are fixture:N; the title and cover lookups go by the local:<path> key a played file has.
execute_process(COMMAND "${SQLITE3}" -cmd "PRAGMA trusted_schema=ON" "${db}" "UPDATE songs SET key = 'local:' || path WHERE key LIKE 'fixture:%'"
  RESULT_VARIABLE rc ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "rekeying the fixture failed: ${err}")
endif()

function(expect_eq what got want)
  if(NOT "${got}" STREQUAL "${want}")
    message(FATAL_ERROR "${what}: got '${got}', expected '${want}'")
  endif()
endfunction()
# The centre of the sidebar row called `name` into ${out}.
function(side_row out dump name)
  if(NOT "${dump}" MATCHES "sidelib_row [0-9]+ ([0-9]+) ([0-9]+) ([0-9]+) ([0-9]+) pinned=[01] open=[01] kind=[0-9]+ ${name}\n")
    message(FATAL_ERROR "no sidebar row '${name}' in:\n${dump}")
  endif()
  math(EXPR cx "${CMAKE_MATCH_1} + ${CMAKE_MATCH_3} / 2")
  math(EXPR cy "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4} / 2")
  # COLLPAGE-8C4F: rows past the sidebar bottom are listed but hidden (the list scrolls); a click there hits the player bar.
  if(NOT "${dump}" MATCHES "hover_regions sidebar ([0-9]+) ([0-9]+) ([0-9]+) ([0-9]+)")
    message(FATAL_ERROR "no hover_regions sidebar line in:\n${dump}")
  endif()
  math(EXPR side_bottom "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4}")
  if(cy GREATER_EQUAL side_bottom)
    message(FATAL_ERROR "the sidebar row '${name}' (centre y ${cy}) is below the sidebar bottom ${side_bottom}; a click there misses it:\n${dump}")
  endif()
  set(${out} "${cx} ${cy}" PARENT_SCOPE)
endfunction()
# One field of the collection line.
function(col_field out dump field)
  if(NOT "${dump}" MATCHES "collection kind=playlist [^\n]*${field}=([^ \n]*)")
    message(FATAL_ERROR "no collection line with ${field} in:\n${dump}")
  endif()
  set(${out} "${CMAKE_MATCH_1}" PARENT_SCOPE)
endfunction()
function(titles_of out dump)
  string(REGEX MATCHALL "plsong [0-9]+ [0-9]+ [0-9]+ [0-9]+ [0-9]+ file=[^ \n]* title=[^\n]*" lines "${dump}")
  set(names "")
  foreach(l IN LISTS lines)
    string(REGEX MATCH "title=(.*)" m "${l}")
    list(APPEND names "${CMAKE_MATCH_1}")
  endforeach()
  set(${out} "${names}" PARENT_SCOPE)
endfunction()
# The centre of a `name=x,y,w,h` rectangle of the collection line.
function(col_rect out dump name)
  if(NOT "${dump}" MATCHES "collection kind=playlist [^\n]* ${name}=([0-9]+),([0-9]+),([0-9]+),([0-9]+)")
    message(FATAL_ERROR "no ${name} rectangle in:\n${dump}")
  endif()
  math(EXPR cx "${CMAKE_MATCH_1} + ${CMAKE_MATCH_3} / 2")
  math(EXPR cy "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4} / 2")
  set(${out} "${cx} ${cy}" PARENT_SCOPE)
endfunction()

# Each open touches Recents and reorders the sidebar, so the row of `name` is read from an idle run right before the run that clicks it.
# `script` is the input after the click, `out` the dump.
function(open_run out name script)
  dui_run(idle_${name} ${common} --input "${WORK}/idle.txt")
  side_row(xy "${idle_${name}}" "${name}")
  file(WRITE "${WORK}/${name}.txt" "click ${xy}\nwait 100\n${script}")
  dui_run(run_${name} ${common} --input "${WORK}/${name}.txt")
  set(${out} "${run_${name}}" PARENT_SCOPE)
endfunction()

set(common --ui desktop --backend mem --view home --clock fixed --stats --db "${db}" --canvas 1280x1000)
dui_run(seed ${common}
  --exec "PLAYLIST_CREATE alpha" --exec "PLAYLIST_ADD_SONG 1 fixture/2.mod" --exec "PLAYLIST_ADD_SONG 1 fixture/1.mod" --exec "PLAYLIST_ADD_SONG 1 fixture/5.sid"
  --exec "PLAYLIST_CREATE beta" --exec "PLAYLIST_ADD_SONG 2 fixture/1.mod"
  --exec "PLAYLIST_CREATE gamma" --exec "PLAYLIST_ADD_SONG 3 fixture/4.it")
file(WRITE "${WORK}/idle.txt" "wait 100\n")

# 1. Open alpha through the sidebar.
open_run(a alpha "")
expect_eq("page" "${a}" "${a}")
if(NOT "${a}" MATCHES "page=collection")
  message(FATAL_ERROR "the page is not the collection page:\n${a}")
endif()
# I1229a: a playlist page keeps the search field as its local row filter (a searchable source page has none).
if(NOT "${a}" MATCHES "collection_tools shown=1 field=1\n")
  message(FATAL_ERROR "a playlist page must show the Search in this collection field (collection_tools shown=1 field=1):\n${a}")
endif()
col_field(opens "${a}" opens)
expect_eq("COLLECTION_OPEN sentinel" "${opens}" "1")
col_field(doms "${a}" dominants)
expect_eq("dominant colours computed once" "${doms}" "1")
col_field(cover "${a}" cover)
expect_eq("alpha has a cover colour" "${cover}" "1")
col_field(col_alpha "${a}" color)
titles_of(t_custom "${a}")
expect_eq("custom order" "${t_custom}" "Main Theme;Intro;Bass Line")

# 2. The colour follows the cover.
open_run(b beta "")
col_field(col_beta "${b}" color)
col_field(cover_b "${b}" cover)
expect_eq("beta has a cover colour" "${cover_b}" "1")
if("${col_alpha}" STREQUAL "${col_beta}")
  message(FATAL_ERROR "alpha and beta show the same header colour ${col_alpha}; it does not come from the covers")
endif()
open_run(g gamma "")
col_field(cover_g "${g}" cover)
expect_eq("gamma has no cover" "${cover_g}" "0")
col_field(doms_g "${g}" dominants)
expect_eq("no dominant colour computed without a cover" "${doms_g}" "0")
message(STATUS "header colours: alpha ${col_alpha} beta ${col_beta}")

# 3. Sort: the button cycles Custom Order to Title.
col_rect(sort_xy "${a}" sortbtn)
open_run(s alpha "click ${sort_xy}\nwait 100\n")
col_field(sort "${s}" sort)
expect_eq("sort mode" "${sort}" "1")
titles_of(t_sorted "${s}")
expect_eq("title order" "${t_sorted}" "Bass Line;Intro;Main Theme")
# I994d5: the order came from the engine (COLLECTION_VIEW applied, order published), not a desktop sort.
col_field(views_s "${s}" views)
col_field(orders_s "${s}" orders)
col_field(eshown_s "${s}" eshown)
expect_eq("COLLECTION_VIEW applied once by the sort button" "${views_s}" "1")
if(orders_s LESS 2)
  message(FATAL_ERROR "the engine published no re-order after the sort: orders=${orders_s}")
endif()
expect_eq("engine shown count after sort" "${eshown_s}" "3")

# 4. Search: type into the field.
col_rect(find_xy "${a}" find)
open_run(q alpha "click ${find_xy}\nwait 100\nkey i\nkey n\nkey t\nkey r\nkey o\nwait 100\n")
col_field(shown "${q}" shown)
expect_eq("rows shown for intro" "${shown}" "1")
col_field(of "${q}" of)
expect_eq("rows in the collection" "${of}" "3")
titles_of(t_found "${q}")
expect_eq("filtered row" "${t_found}" "Intro")
col_field(views_q "${q}" views)
col_field(eshown_q "${q}" eshown)
if(views_q LESS 1)
  message(FATAL_ERROR "the search sent no COLLECTION_VIEW: views=${views_q}")
endif()
expect_eq("engine shown count for intro" "${eshown_q}" "1")
open_run(q2 alpha "click ${find_xy}\nkey i\nkey n\nkey t\nkey r\nkey o\nkey backspace\nkey backspace\nkey backspace\nkey backspace\nkey backspace\nwait 100\n")
col_field(shown2 "${q2}" shown)
expect_eq("rows shown after clearing the search" "${shown2}" "3")

# I1550-KEYS: the Grid / Cover Flow / List chooser never draws over the sort button, the tag chip or the find field. Johan saw it
# on a narrow window (2026-11-27): the chooser laid out right to left past the sort button. Narrow canvases move it up to the
# Back row instead. `collection_views chooser=x,y,w,h` is the union of the three segments.
function(rect_of out dump line name)
  if(NOT "${dump}" MATCHES "${line} [^\n]*${name}=([0-9-]+),([0-9-]+),([0-9-]+),([0-9-]+)")
    message(FATAL_ERROR "no ${name} rectangle on the `${line}` line in:\n${dump}")
  endif()
  set(${out} "${CMAKE_MATCH_1};${CMAKE_MATCH_2};${CMAKE_MATCH_3};${CMAKE_MATCH_4}" PARENT_SCOPE)
endfunction()
function(expect_apart what a b)
  list(GET a 0 ax)
  list(GET a 1 ay)
  list(GET a 2 aw)
  list(GET a 3 ah)
  list(GET b 0 bx)
  list(GET b 1 by)
  list(GET b 2 bw)
  list(GET b 3 bh)
  math(EXPR ar "${ax} + ${aw}")
  math(EXPR ab "${ay} + ${ah}")
  math(EXPR br "${bx} + ${bw}")
  math(EXPR bb "${by} + ${bh}")
  if(ax LESS br AND bx LESS ar AND ay LESS bb AND by LESS ab)
    message(FATAL_ERROR "${what}: chooser ${a} overlaps ${b}")
  endif()
endfunction()
# Only the width moves the chooser. The narrow cases keep a 1000 px height: at 1024x700 the sidebar chips wrap to five lines and the
# alpha row (y 674..722) sits under the player bar, so open_run's click never opened the page (no `collection_views` line at all).
foreach(canvas 1280x800 1024x1000 900x1000)
  set(common --ui desktop --backend mem --view home --clock fixed --stats --db "${db}" --canvas ${canvas})
  open_run(v alpha "")
  rect_of(ch "${v}" "collection_views" chooser)
  rect_of(sb "${v}" "collection kind=playlist" sortbtn)
  rect_of(fd "${v}" "collection kind=playlist" find)
  expect_apart("${canvas} sort button" "${ch}" "${sb}")
  expect_apart("${canvas} find field" "${ch}" "${fd}")
  if("${v}" MATCHES "collection_views [^\n]*tagshown=1")
    rect_of(tg "${v}" "collection_views" tagbtn)
    expect_apart("${canvas} tag chip" "${ch}" "${tg}")
  endif()
endforeach()

# I1550-KEYS (design: collection page view chooser / Cover Flow keys, I1388L-VIEW): Left/Right step the Cover Flow from every
# focus that has no caret to move. Johan 2026-11-27: "arrow keys dont work". Before the fix an empty find field (clicked before
# or after the chooser), or the sidebar focus ring, kept the keyboard and Right did nothing.
set(common --ui desktop --backend mem --view home --clock fixed --stats --db "${db}" --canvas 1280x800)
open_run(f0 alpha "")
rect_of(ch "${f0}" "collection_views" chooser)
list(GET ch 0 chx)
list(GET ch 1 chy)
list(GET ch 2 chw)
list(GET ch 3 chh)
math(EXPR fx "${chx} + ${chw} / 2") # the middle segment is Cover Flow (vi 1 -> col_view 2)
math(EXPR fy "${chy} + ${chh} / 2")
set(flow_xy "${fx} ${fy}")
open_run(f1 alpha "click ${flow_xy}\nwait 100\n") # saves ui.collection_view 2 in WORK/cfg for the runs below
if(NOT "${f1}" MATCHES "flow draws [1-9][0-9]* centre 0\n")
  message(FATAL_ERROR "the chooser's middle segment did not open the Cover Flow:\n${f1}")
endif()
col_rect(ffind_xy "${f1}" find)
foreach(case "plain|" "find-empty|click ${ffind_xy}\nwait 100\n" "find-then-chooser|click ${ffind_xy}\nwait 100\nclick ${flow_xy}\nwait 100\n"
             "sidebar-focus|key tab\nwait 100\n")
  string(REPLACE "|" ";" parts "${case}")
  list(GET parts 0 cname)
  list(LENGTH parts np)
  set(pre "")
  if(np GREATER 1)
    list(GET parts 1 pre)
  endif()
  open_run(fk alpha "${pre}key right\nwait 600\n")
  if(NOT "${fk}" MATCHES "flow draws [1-9][0-9]* centre 1\n")
    string(REGEX MATCH "flow draws [^\n]*" got "${fk}")
    message(FATAL_ERROR "I1550-KEYS ${cname}: Right did not move the Cover Flow centre 0 -> 1 (${got})")
  endif()
endforeach()
