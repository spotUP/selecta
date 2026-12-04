# dui-nowplaying (DUI-P4-7): the desktop Now Playing panel with synced lyrics, metadata pairs, up next, like and rating.
# -DSELECTA -DWORK -DGOLDEN. Fixture: tests/m3/lyrics/ambient.{mod,lrc}.
# 1. At each SEEK time the dumped `lyrics line N at T` is the index of the last LRC line with a time <= T, computed here from
#    the LRC file (not hard-coded); the index must advance across the times.
# 2. STAT_META_PANEL_ROWS (the meta_panel line) equals the panel pair count the dump prints and the number of `meta` lines,
#    and equals the number of metadata fields the script set (one RATE).
# 3. The panel drew (sentinel `nowplaying draws`) and a golden hash pins the frame.
# 2b. I404: the dump line `nowplaying inset left L right R token T` has L == R == T.
# 3b. I257: genart runs once per Now Playing draw (`genart N` equals `draws N` in the dump).
# 4. I288: a click on the fourth rating mark of an unrated song fills four marks in the same run (`rating N` in the dump is
#    the count the last Now Playing draw filled). Run A reads the mark rectangles, run B clicks there.
# 4b. I446: `nowplaying title Y H like L artist A`: H is 28 with no artist (46 with one; I619 bigger title), and L - Y - H is 4.
get_filename_component(HERE "${CMAKE_CURRENT_LIST_FILE}" DIRECTORY)
include("${HERE}/dui_run.cmake")
set(fx "${HERE}/../m3/lyrics")
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
file(READ "${fx}/ambient.lrc" lrc)
string(REGEX MATCHALL "\\[[0-9]+:[0-9]+\\.[0-9]+\\]" stamps "${lrc}")
set(times "")
foreach(s IN LISTS stamps)
  string(REGEX MATCH "\\[([0-9]+):([0-9]+)\\.([0-9]+)\\]" m "${s}")
  math(EXPR mm "${CMAKE_MATCH_1} * 60000 + ${CMAKE_MATCH_2} * 1000")
  string(SUBSTRING "${CMAKE_MATCH_3}00" 0 3 frac)
  string(REGEX REPLACE "^0+([0-9])" "\\1" frac "${frac}")
  math(EXPR t "${mm} + ${frac}")
  list(APPEND times ${t})
endforeach()
list(LENGTH times line_count)
if(line_count LESS 4)
  message(FATAL_ERROR "the LRC fixture has too few timed lines (${line_count})")
endif()

function(np_run tag seek_ms)
  file(REMOVE_RECURSE "${WORK}/cfg" "${WORK}/${tag}.db")
  file(WRITE "${WORK}/${tag}.txt" "wait 300\n")
  dui_run(o --db "${WORK}/${tag}.db" --ui desktop --backend mem --view home --canvas 1280x800 --clock fixed --stats
    --exec "LIBRARY_SCAN ${fx}" --exec "OPEN ${fx}/ambient.mod" --exec "RATE 4" --exec "SEEK ${seek_ms}"
    --input "${WORK}/${tag}.txt")
  if(NOT "${o}" MATCHES "lyrics line (-?[0-9]+) at ([0-9]+)")
    message(FATAL_ERROR "no lyrics sentinel in:\n${o}")
  endif()
  set(${tag}_line "${CMAKE_MATCH_1}" PARENT_SCOPE)
  if(NOT "${o}" MATCHES "nowplaying draws ([0-9]+) pairs ([0-9]+) genart ([0-9]+)")
    message(FATAL_ERROR "no nowplaying sentinel in:\n${o}")
  endif()
  set(${tag}_draws "${CMAKE_MATCH_1}" PARENT_SCOPE)
  set(${tag}_pairs "${CMAKE_MATCH_2}" PARENT_SCOPE)
  set(${tag}_genart "${CMAKE_MATCH_3}" PARENT_SCOPE)
  # I404: art tile, heart, title and metadata sit one spacing token from the panel edge, left and right alike.
  if(NOT "${o}" MATCHES "nowplaying inset left (-?[0-9]+) right (-?[0-9]+) token ([0-9]+)")
    message(FATAL_ERROR "no nowplaying inset line in:\n${o}")
  endif()
  if(NOT CMAKE_MATCH_1 EQUAL CMAKE_MATCH_3 OR NOT CMAKE_MATCH_2 EQUAL CMAKE_MATCH_3 OR CMAKE_MATCH_3 LESS 1)
    message(FATAL_ERROR "Now Playing inset left ${CMAKE_MATCH_1} right ${CMAKE_MATCH_2}, want both equal to the spacing token ${CMAKE_MATCH_3}")
  endif()
  # I443: the cover spans the panel's full content width (one spacing token in from each edge) and stays square.
  set(tok "${CMAKE_MATCH_3}")
  if(NOT "${o}" MATCHES "nowplaying art (-?[0-9]+) (-?[0-9]+) ([0-9]+) ([0-9]+) panel (-?[0-9]+) (-?[0-9]+) ([0-9]+) ([0-9]+)")
    message(FATAL_ERROR "no nowplaying art line in:\n${o}")
  endif()
  math(EXPR want "${CMAKE_MATCH_7} - 2 * ${tok}") # I1377: the cover is inset by the spacing token on both sides
  math(EXPR want_x "${CMAKE_MATCH_5} + ${tok}")
  math(EXPR want_y "${CMAKE_MATCH_6} + ${tok}") # I1377: the gap above the cover equals the side gaps
  if(NOT CMAKE_MATCH_2 EQUAL want_y)
    message(FATAL_ERROR "Now Playing cover top is y ${CMAKE_MATCH_2}, want ${want_y} (panel top ${CMAKE_MATCH_6} + token ${tok})")
  endif()
  if(NOT CMAKE_MATCH_3 EQUAL want OR NOT CMAKE_MATCH_4 EQUAL CMAKE_MATCH_3 OR NOT CMAKE_MATCH_1 EQUAL want_x)
    message(FATAL_ERROR "Now Playing cover is ${CMAKE_MATCH_3}x${CMAKE_MATCH_4} at x ${CMAKE_MATCH_1}, want a ${want}x${want} square at x ${want_x} (panel width ${CMAKE_MATCH_7}, token ${tok})")
  endif()
  # I446: with no artist the title block is one line high, and the like row sits 4 px under the title block either way.
  if(NOT "${o}" MATCHES "nowplaying title (-?[0-9]+) ([0-9]+) like (-?[0-9]+) artist ([01])")
    message(FATAL_ERROR "no nowplaying title line in:\n${o}")
  endif()
  if(CMAKE_MATCH_4 EQUAL 0)
    set(want_h 28)
  else()
    set(want_h 46)
  endif()
  math(EXPR gap "${CMAKE_MATCH_3} - ${CMAKE_MATCH_1} - ${CMAKE_MATCH_2}")
  if(NOT CMAKE_MATCH_2 EQUAL want_h OR NOT gap EQUAL 4)
    message(FATAL_ERROR "Now Playing title block is ${CMAKE_MATCH_2} px high with the like row ${gap} px under it (artist ${CMAKE_MATCH_4}); want ${want_h} px and 4 px")
  endif()
  # I447: a metadata label and its value stay together: the value column starts at most one spacing token after the
  # widest label ends, however wide the panel is.
  if(NOT "${o}" MATCHES "nowplaying keys end (-?[0-9]+) value (-?[0-9]+)")
    message(FATAL_ERROR "no nowplaying keys line in:\n${o}")
  endif()
  math(EXPR kgap "${CMAKE_MATCH_2} - ${CMAKE_MATCH_1}")
  if(kgap LESS 0 OR kgap GREATER tok)
    message(FATAL_ERROR "Now Playing label ends at ${CMAKE_MATCH_1} and its value starts at ${CMAKE_MATCH_2}: gap ${kgap} px, want at most the spacing token ${tok}")
  endif()
  if(NOT "${o}" MATCHES "meta_panel panel_loads=[0-9]+ meta_panel_rows=([0-9]+)")
    message(FATAL_ERROR "no meta_panel stat in:\n${o}")
  endif()
  set(${tag}_rows "${CMAKE_MATCH_1}" PARENT_SCOPE)
  string(REGEX MATCHALL "\nmeta [0-9]+ [^\n]*" mlines "\n${o}")
  list(LENGTH mlines ml)
  set(${tag}_mlines "${ml}" PARENT_SCOPE)
  dui_stat(h "${o}" desktop canvas_hash)
  set(${tag}_hash "${h}" PARENT_SCOPE)
endfunction()

set(expected_pairs 2) # Genre (Amiga, from the module format, I1392) and Rating from RATE 4 (I1474: the Liked row is gone, Rating says it)
set(prev -2)
foreach(seek 1000 5000 12500)
  np_run(s${seek} ${seek})
  set(want -1)
  set(i 0)
  foreach(t IN LISTS times)
    if(NOT t GREATER ${seek})
      set(want ${i})
    endif()
    math(EXPR i "${i} + 1")
  endforeach()
  if(NOT s${seek}_line EQUAL want)
    message(FATAL_ERROR "at ${seek} ms the highlighted lyric line is ${s${seek}_line}, the LRC says ${want}")
  endif()
  if(NOT s${seek}_line GREATER prev)
    message(FATAL_ERROR "the lyric line did not advance at ${seek} ms (${s${seek}_line} after ${prev})")
  endif()
  set(prev ${s${seek}_line})
  if(s${seek}_draws LESS 1)
    message(FATAL_ERROR "the Now Playing panel did not draw at ${seek} ms")
  endif()
  # The artwork is generated once per Now Playing draw: the tint is sampled from that one drawing.
  if(NOT s${seek}_genart EQUAL s${seek}_draws)
    message(FATAL_ERROR "at ${seek} ms the panel drew ${s${seek}_draws} times and ran genart ${s${seek}_genart} times, want one per draw")
  endif()
  if(NOT s${seek}_rows EQUAL expected_pairs OR NOT s${seek}_pairs EQUAL expected_pairs OR NOT s${seek}_mlines EQUAL expected_pairs)
    message(FATAL_ERROR "at ${seek} ms: META_PANEL_ROWS=${s${seek}_rows} dump pairs=${s${seek}_pairs} meta lines=${s${seek}_mlines}, want ${expected_pairs}")
  endif()
endforeach()
if(s1000_hash STREQUAL s12500_hash)
  message(FATAL_ERROR "the frame did not change when the lyric line advanced")
endif()

set(gfile "${GOLDEN}/desktop/nowplaying-rgba32-1280x800@1.hash")
if("$ENV{SELECTA_GOLDEN_UPDATE}" STREQUAL "1")
  file(WRITE "${gfile}" "${s12500_hash}\n")
endif()
if(NOT EXISTS "${gfile}")
  message(FATAL_ERROR "missing golden ${gfile} (hash ${s12500_hash}); create it with SELECTA_GOLDEN_UPDATE=1")
endif()
file(STRINGS "${gfile}" want LIMIT_COUNT 1)
if(NOT s12500_hash STREQUAL want)
  message(FATAL_ERROR "nowplaying hash ${s12500_hash} differs from golden ${want} (${gfile})")
endif()

# 8c4f: a logged-out vote opens the login and sends nothing, local songs too; these checks rate, so the run is logged in.
# 8C4F-REGRESS-12: the token goes in after np_rate_run wipes cfg; written before it, every run was logged out and the click opened the login.
function(np_rate_run tag input)
  set(view home)
  if(ARGC GREATER 2)
    set(view "${ARGV2}")
  endif()
  file(REMOVE_RECURSE "${WORK}/cfg" "${WORK}/${tag}.db")
  file(WRITE "${WORK}/cfg/devilbox.token" "test-token\n")
  file(WRITE "${WORK}/cfg/devilbox.user" "tester\n")
  file(WRITE "${WORK}/${tag}.txt" "${input}")
  dui_run(o --db "${WORK}/${tag}.db" --ui desktop --backend mem --view ${view} --canvas 1280x800 --clock fixed --stats
    --exec "LIBRARY_SCAN ${fx}" --exec "OPEN ${fx}/ambient.mod" --exec "SEEK 1000" --input "${WORK}/${tag}.txt")
  if(NOT "${o}" MATCHES "rating (-?[0-9]+) liked ([01]) mark (-?[0-9]+) (-?[0-9]+) ([0-9]+) ([0-9]+) step ([0-9]+)")
    message(FATAL_ERROR "no rating sentinel in:\n${o}")
  endif()
  set(${tag}_rating "${CMAKE_MATCH_1}" PARENT_SCOPE)
  set(${tag}_liked "${CMAKE_MATCH_2}" PARENT_SCOPE)
  set(${tag}_x "${CMAKE_MATCH_3}" PARENT_SCOPE)
  set(${tag}_y "${CMAKE_MATCH_4}" PARENT_SCOPE)
  set(${tag}_w "${CMAKE_MATCH_5}" PARENT_SCOPE)
  set(${tag}_step "${CMAKE_MATCH_7}" PARENT_SCOPE)
endfunction()

np_rate_run(ra "wait 30\n")
if(NOT ra_rating EQUAL 0)
  message(FATAL_ERROR "an unrated song shows ${ra_rating} filled rating marks")
endif()
math(EXPR cx "${ra_x} + 3 * ${ra_step} + ${ra_w} / 2")
math(EXPR cy "${ra_y} + ${ra_w} / 2")
np_rate_run(rb "wait 30\nmove ${cx} ${cy}\nclick ${cx} ${cy}\nwait 30\n")
if(NOT rb_rating EQUAL 4)
  message(FATAL_ERROR "after a click on the fourth rating mark at ${cx},${cy} the panel fills ${rb_rating} marks, want 4")
endif()

# RETEST8-RATE-8C4F: the panel marks take a click on every page, not only Home/Library. On Queue (and Playlists, collection,
#    song list pages) the click returned before desk_click, so the marks were dead there ("i can still only rate in the middle column").
np_rate_run(rq0 "wait 30\n" queue)
math(EXPR qx "${rq0_x} + 3 * ${rq0_step} + ${rq0_w} / 2")
math(EXPR qy "${rq0_y} + ${rq0_w} / 2")
np_rate_run(rq "wait 30\nmove ${qx} ${qy}\nclick ${qx} ${qy}\nwait 30\n" queue)
if(NOT rq_rating EQUAL 4)
  message(FATAL_ERROR "on the Queue page a click on the fourth Now Playing rating mark at ${qx},${qy} fills ${rq_rating} marks, want 4")
endif()

# I306: a click on the mark of the stored rating sends RATE 0 and clears it; the heart click is LIKE, which toggles.
np_rate_run(rc "wait 30\nmove ${cx} ${cy}\nclick ${cx} ${cy}\nwait 30\nclick ${cx} ${cy}\nwait 30\n")
if(NOT rc_rating EQUAL 0)
  message(FATAL_ERROR "a second click on the fourth rating mark leaves ${rc_rating} marks filled, want 0 (RATE 0)")
endif()

# MAC-RATING-PANEL-CLICK: with no song in the panel there is nothing to rate, so no marks are drawn (they were drawn and took no click).
file(REMOVE_RECURSE "${WORK}/cfg" "${WORK}/rn.db")
file(WRITE "${WORK}/rn.txt" "wait 30\nclick ${cx} ${cy}\nwait 30\n")
dui_run(rn_o --db "${WORK}/rn.db" --ui desktop --backend mem --view home --canvas 1280x800 --clock fixed --stats
  --exec "LIBRARY_SCAN ${fx}" --input "${WORK}/rn.txt")
if(NOT "${rn_o}" MATCHES "rating (-?[0-9]+) liked ([01]) mark (-?[0-9]+) (-?[0-9]+) ([0-9]+) ([0-9]+) step")
  message(FATAL_ERROR "no rating sentinel without a song in:\n${rn_o}")
endif()
if(NOT CMAKE_MATCH_5 EQUAL 0)
  message(FATAL_ERROR "with no song the panel draws rating marks ${CMAKE_MATCH_5} wide, want none")
endif()

# I306: the heart shows the liked state of the playing song (`liked N` in the dump is what the last Now Playing draw showed).
#    Not liked: 0. After a LIKE: 1 in the same run. I1432: LIKE rates 5 stars and no longer toggles, so a second LIKE keeps 1.
if(NOT ra_liked EQUAL 0)
  message(FATAL_ERROR "an unliked song shows the heart as liked")
endif()
function(np_like_run tag input)
  file(REMOVE_RECURSE "${WORK}/cfg" "${WORK}/${tag}.db")
  file(WRITE "${WORK}/${tag}.txt" "wait 30\n")
  dui_run(o --db "${WORK}/${tag}.db" --ui desktop --backend mem --view home --canvas 1280x800 --clock fixed --stats
    --exec "LIBRARY_SCAN ${fx}" --exec "OPEN ${fx}/ambient.mod" --exec "SEEK 1000" ${input} --input "${WORK}/${tag}.txt")
  if(NOT "${o}" MATCHES "rating (-?[0-9]+) liked ([01]) mark")
    message(FATAL_ERROR "no liked sentinel in:\n${o}")
  endif()
  set(${tag}_liked "${CMAKE_MATCH_2}" PARENT_SCOPE)
endfunction()
np_like_run(la "--exec;LIKE")
if(NOT la_liked EQUAL 1)
  message(FATAL_ERROR "after LIKE the Now Playing heart shows liked=${la_liked}, want 1")
endif()
np_like_run(lb "--exec;LIKE;--exec;LIKE")
if(NOT lb_liked EQUAL 1)
  message(FATAL_ERROR "after LIKE twice the Now Playing heart shows liked=${lb_liked}, want 1 (LIKE rates 5, I1432)")
endif()

# 5. I290: a tracker song message has several lines (message.it: three, libopenmpt joins them with a newline). The panel lays
#    them out as wrapped lines (`message lines 3`) and no control character reaches a glyph (missing_glyphs 0).
file(REMOVE_RECURSE "${WORK}/cfg" "${WORK}/msg.db")
file(WRITE "${WORK}/msg.txt" "wait 300\n")
dui_run(om --db "${WORK}/msg.db" --ui desktop --backend mem --view home --canvas 1280x800 --clock fixed --stats
  --exec "LIBRARY_SCAN ${fx}" --exec "OPEN ${fx}/message.it" --input "${WORK}/msg.txt")
if(NOT "${om}" MATCHES "message lines ([0-9]+)")
  message(FATAL_ERROR "no message-lines sentinel in:\n${om}")
endif()
if(NOT CMAKE_MATCH_1 EQUAL 3)
  message(FATAL_ERROR "the three-line song message laid out ${CMAKE_MATCH_1} lines, want 3")
endif()
dui_stat(msg_missing "${om}" desktop missing_glyphs)
if(NOT msg_missing EQUAL 0)
  message(FATAL_ERROR "the song message painted ${msg_missing} missing-glyph boxes (a control character reached a glyph)")
endif()

# 5. (I361) The Now Playing page draws the open song's title line, and no text draw asks for a size outside the type scale:
#    a draw with an unknown size gets no atlas and paints nothing (the 28 px headings and title were invisible on every
#    backend). `font_misses` counts those draws; it must be 0.
dui_run(op --db "${WORK}/page.db" --ui desktop --backend mem --view nowplaying --canvas 1280x800 --clock fixed --stats
  --exec "OPEN ${fx}/ambient.mod")
if(NOT "${op}" MATCHES "np_page_text title=\\[([^]]+)\\] artist=\\[[^]]*\\] font_misses=([0-9]+)")
  message(FATAL_ERROR "the Now Playing page drew no title for the open song in:\n${op}")
endif()
if(NOT CMAKE_MATCH_2 EQUAL 0)
  message(FATAL_ERROR "${CMAKE_MATCH_2} text draws used a size outside the type scale and painted nothing")
endif()

# 6. I1274: the whole STIL entry of a SID song shows in the right panel. The HVSC importer stores the note as the sticker
#    stil.comment (a COMMENT of many continuation lines, joined with spaces, well over 256 bytes) and the title and author as
#    stil.title / stil.artist. The panel wraps each value into its column and grows the row (`nowplaying pair lines N`): the
#    note alone needs at least 6 lines, one word-less run is longer than the panel is wide, and the lines of the three rows add up.
#    Before the fix a value was one 16 px row, cut with an ellipsis (and the 1024 byte engine buffer dropped a long note whole).
file(REMOVE_RECURSE "${WORK}/sid" "${WORK}/stil.db" "${WORK}/cfg")
file(MAKE_DIRECTORY "${WORK}/sid")
file(COPY_FILE "${HERE}/../m3/fixtures/sid_basic.sid" "${WORK}/sid/stil.sid")
file(WRITE "${WORK}/stil.txt" "wait 300\n")
dui_run(os0 --db "${WORK}/stil.db" --ui desktop --backend mem --view home --canvas 1280x800 --clock fixed --stats
  --exec "LIBRARY_SCAN ${WORK}/sid" --input "${WORK}/stil.txt")
set(stil_note "")
foreach(i RANGE 1 14)
  string(APPEND stil_note "Line${i} of the STIL comment tells the story of this tune and how it was made in nineteen eighty five. ")
endforeach()
string(APPEND stil_note "Unbroken_run_longer_than_the_whole_right_panel_is_wide_so_that_the_wrapper_has_to_break_inside_a_word_to_show_all_of_it")
string(LENGTH "${stil_note}" stil_len)
if(stil_len LESS 1400)
  message(FATAL_ERROR "the STIL fixture note is ${stil_len} bytes, want over 1400 (more than the old 1024 byte panel buffer)")
endif()
string(REPLACE "'" "''" stil_sql_note "${stil_note}")
file(WRITE "${WORK}/stil.sql"
  "INSERT INTO stickers(key, name, value) SELECT key, 'stil.comment', '${stil_sql_note}' FROM songs WHERE path LIKE '%stil.sid';\n"
  "INSERT INTO stickers(key, name, value) SELECT key, 'stil.title', 'Commando (main tune)' FROM songs WHERE path LIKE '%stil.sid';\n"
  "SELECT count(*) FROM stickers WHERE name LIKE 'stil.%';\n")
execute_process(COMMAND "${SQLITE3}" -cmd "PRAGMA trusted_schema=ON" "${WORK}/stil.db" INPUT_FILE "${WORK}/stil.sql"
  RESULT_VARIABLE src ERROR_VARIABLE serr OUTPUT_VARIABLE sout)
if(NOT src EQUAL 0)
  message(FATAL_ERROR "seeding the STIL stickers failed: ${serr}")
endif()
if(NOT "${sout}" MATCHES "^2")
  message(FATAL_ERROR "the scan did not index stil.sid (stickers seeded: ${sout}) in ${WORK}/stil.db")
endif()
dui_run(os --db "${WORK}/stil.db" --ui desktop --backend mem --view home --canvas 1280x800 --clock fixed --stats
  --exec "OPEN ${WORK}/sid/stil.sid" --input "${WORK}/stil.txt")
if(NOT "${os}" MATCHES "nowplaying pair lines ([0-9]+) view ([0-9]+) ([0-9]+) ([0-9]+) max ([0-9]+) scroll ([0-9]+)")
  message(FATAL_ERROR "no pair-lines sentinel in:\n${os}")
endif()
set(stil_lines "${CMAKE_MATCH_1}")
set(stil_view_h "${CMAKE_MATCH_4}")
set(stil_max "${CMAKE_MATCH_5}")
math(EXPR stil_px "${CMAKE_MATCH_2} + 20")
math(EXPR stil_py "${CMAKE_MATCH_3} + 10")
if(NOT "${os}" MATCHES "nowplaying draws ([0-9]+) pairs ([0-9]+)")
  message(FATAL_ERROR "no nowplaying sentinel in:\n${os}")
endif()
if(CMAKE_MATCH_2 LESS 2)
  message(FATAL_ERROR "the panel drew ${CMAKE_MATCH_2} pairs, want the STIL note and the STIL title (2): the long note was dropped")
endif()
# the note is 14 sentences of ~100 characters in a 320 px panel: far more than 6 lines; the title is one more
if(stil_lines LESS 7)
  message(FATAL_ERROR "the STIL entry laid out ${stil_lines} lines in the Now Playing panel, want at least 7 (the note alone is over 6)")
endif()
# the note is taller than the panel: the block is clipped to a view and scrolls under the wheel (max > 0); one wheel notch moves it
if(stil_max LESS 1)
  message(FATAL_ERROR "the STIL block is not taller than its view (max ${stil_max}); the scroll case tests nothing in:\n${os}")
endif()
# I1277 (Johan: "ok now i see it.. but it sucks... 1 row and how should the user know to scrollwheel there.."): on the
# 1280x800 window the cover and the visualizer leave under 200 px, and the 120 px tail pushed the view to its 16 px floor:
# one row. A scrolling block keeps several lines (at least 6 of 12 px text, 84 px) and draws a scrollbar that says it scrolls.
if(stil_view_h LESS 84)
  message(FATAL_ERROR "the scrolling STIL block is ${stil_view_h} px high on a 1280x800 window, want at least 84 (6 lines); it showed one 16 px row in:\n${os}")
endif()
if(NOT "${os}" MATCHES "nowplaying bar draws ([0-9]+) handle ([0-9]+) ([0-9]+) ([0-9]+) ([0-9]+)" OR CMAKE_MATCH_1 LESS 1 OR CMAKE_MATCH_5 LESS 1)
  message(FATAL_ERROR "the scrolling STIL block drew no scrollbar (nothing says it scrolls) in:\n${os}")
endif()
math(EXPR stil_bar_x "${CMAKE_MATCH_2} + 2")
math(EXPR stil_bar_below "${CMAKE_MATCH_3} + ${CMAKE_MATCH_5} + 20")
set(stil_handle_y "${CMAKE_MATCH_3}")
# a click on the track under the handle moves the block one view and the handle with it
file(WRITE "${WORK}/stil3.txt" "wait 300\nclick ${stil_bar_x} ${stil_bar_below}\nwait 100\n")
dui_run(os3 --db "${WORK}/stil.db" --ui desktop --backend mem --view home --canvas 1280x800 --clock fixed --stats
  --exec "OPEN ${WORK}/sid/stil.sid" --input "${WORK}/stil3.txt")
if(NOT "${os3}" MATCHES "nowplaying pair lines [0-9]+ view [0-9]+ [0-9]+ [0-9]+ max [0-9]+ scroll ([0-9]+)" OR CMAKE_MATCH_1 LESS 1)
  message(FATAL_ERROR "a click on the STIL scrollbar track did not scroll the block in:\n${os3}")
endif()
if(NOT "${os3}" MATCHES "nowplaying bar draws [0-9]+ handle [0-9]+ ([0-9]+) " OR NOT CMAKE_MATCH_1 GREATER stil_handle_y)
  message(FATAL_ERROR "the STIL scrollbar handle did not move down with the block (was at y ${stil_handle_y}) in:\n${os3}")
endif()
file(WRITE "${WORK}/stil2.txt" "move ${stil_px} ${stil_py}\nwheel 0 -3\nwait 100\n")
dui_run(os2 --db "${WORK}/stil.db" --ui desktop --backend mem --view home --canvas 1280x800 --clock fixed --stats
  --exec "OPEN ${WORK}/sid/stil.sid" --input "${WORK}/stil2.txt")
if(NOT "${os2}" MATCHES "nowplaying pair lines [0-9]+ view [0-9]+ [0-9]+ [0-9]+ max [0-9]+ scroll ([0-9]+)" OR CMAKE_MATCH_1 LESS 1)
  message(FATAL_ERROR "the wheel over the STIL block did not scroll it in:\n${os2}")
endif()
