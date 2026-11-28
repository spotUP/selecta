# dui-youtube-dclick-stall (I1540-HANG): a double click on a YouTube Search row must not stall the live UI while yt-dlp is slow.
# -DSELECTA -DWORK. No network: a fake yt-dlp first on PATH (pattern of search_youtube.cmake) answers a search at once and
# sleeps 3 s on every other call (play pipe, video -g resolve), the slow helper Johan's beach ball waited on.
#  1. a mem run finds the YouTube chip (online_chip scope=youtube) and, after `chip` Enter, the first result row (searchrow);
#  2. the real live SDL loop (dummy driver counted live, SELECTA_SDL_TEST_LIVE=1) clicks the chip, types the query, then double
#     clicks the row with the timed tokens d1/u1 then D1/U1 (D/U carry clicks=2, backend_sdl.c), quit 5 s later;
#  3. the run took the double click (online plays >= 1) and no UI wait was more than 200 ms from the last one
#     (ui_gap_ms_max of apps/selecta/main.c, the dui-engine-thread-stall trace, pump included).
get_filename_component(HERE "${CMAKE_CURRENT_LIST_FILE}" DIRECTORY)
include("${HERE}/dui_run.cmake")
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}/bin")
dui_require_sdl()
file(WRITE "${WORK}/bin/yt-dlp" "#!/bin/sh
case \"$*\" in
*ytsearch*) echo '{\"entries\":[{\"id\":\"aaaaaaaaaaa\",\"title\":\"Chip Dream\",\"uploader\":\"up_one\",\"duration\":10},{\"id\":\"bbbbbbbbbbb\",\"title\":\"Second\",\"channel\":\"ch_two\"}]}' ;;
*) sleep 3; exit 1 ;;
esac
")
file(CHMOD "${WORK}/bin/yt-dlp" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
set(ENV{SELECTA_CACHE_DIR} "${WORK}/cache")
set(ENV{SELECTA_YTDLP_DIRS} "${WORK}/none") # hermetic: no real Homebrew yt-dlp
set(ENV{SELECTA_YTMUSIC} "0") # no live YouTube Music call
set(ENV{SELECTA_NET_ALLOW} "127.0.0.1") # every other fan-out source blocked, as dui-search-youtube does
if(EXISTS "/usr/bin/yt-dlp" OR EXISTS "/bin/yt-dlp")
  message(FATAL_ERROR "SELECTA_SKIP: a real yt-dlp sits in the system path")
endif()
set(ENV{PATH} "${WORK}/bin:/usr/bin:/bin")

file(WRITE "${WORK}/in.txt" "wait 300\n")
dui_run(base --db "${WORK}/library.db" --ui desktop --backend mem --view search --canvas 2000x800 --clock fixed --stats --input "${WORK}/in.txt")
if(NOT "${base}" MATCHES "online_chip [0-9]+ (-?[0-9]+) (-?[0-9]+) ([0-9]+) ([0-9]+) scope=youtube\n")
  message(FATAL_ERROR "no youtube online_chip on the Search page:\n${base}")
endif()
math(EXPR cx "${CMAKE_MATCH_1} + ${CMAKE_MATCH_3} / 2")
math(EXPR cy "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4} / 2")
file(REMOVE "${WORK}/library.db")
file(WRITE "${WORK}/in.txt" "wait 300\nmove ${cx} ${cy}\nclick ${cx} ${cy}\nwait 20\nkey c\nkey h\nkey i\nkey p\nkey enter\nwait 500\n")
dui_run(found --db "${WORK}/library.db" --ui desktop --backend mem --view search --canvas 2000x800 --clock fixed --stats --input "${WORK}/in.txt")
if(NOT "${found}" MATCHES "online_row 0 (-?[0-9]+) (-?[0-9]+) ([0-9]+) ([0-9]+) youtube:aaaaaaaaaaa\n")
  message(FATAL_ERROR "no online_row 0 for the YouTube hit:\n${found}")
endif()
math(EXPR x "${CMAKE_MATCH_1} + 40")
math(EXPR y "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4} / 2")
file(REMOVE "${WORK}/library.db")

set(ENV{SDL_VIDEODRIVER} dummy)
set(ENV{SELECTA_SDL_TEST_LIVE} 1)
set(ENV{SELECTA_SDL_TEST_TIMED} "m${cx},${cy}@1500 d1,${cx},${cy}@1550 u1,${cx},${cy}@1600 tchip@1700 kd@1800 m${x},${y}@3900 d1,${x},${y}@4000 u1,${x},${y}@4040 D1,${x},${y}@4100 U1,${x},${y}@4140 q@9000")
dui_run(o --db "${WORK}/library.db" --ui desktop --backend sdl --view search --canvas 2000x800 --stats)
# online_click plays a hit on clicks>=2 and counts it in the online line's plays= (not desktop double_clicks, the song-row counter)
if(NOT "${o}" MATCHES "online scope=youtube [^\n]* plays=([1-9][0-9]*)")
  message(FATAL_ERROR "the live run took no double click on the YouTube row (no online plays):\n${o}\nstderr:\n${o_err}")
endif()
if(NOT "${o}" MATCHES "ui_gap_ms_max=([0-9]+)")
  message(FATAL_ERROR "no ui_gap_ms_max line in:\n${o}")
endif()
if(CMAKE_MATCH_1 GREATER 200)
  message(FATAL_ERROR "I1540-HANG: a frame stalled ${CMAKE_MATCH_1} ms (want <= 200) after the double click on a YouTube row with a 3 s yt-dlp:\n${o}\nstderr:\n${o_err}")
endif()
message(STATUS "youtube_dclick_stall_ok gap=${CMAKE_MATCH_1} double_clicks=${dc}")
