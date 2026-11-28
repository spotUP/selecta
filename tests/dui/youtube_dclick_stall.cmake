# dui-youtube-dclick-stall (I1540-HANG): a double click on a YouTube Search row must not stall the live UI while yt-dlp is slow.
# -DSELECTA -DWORK. No network: a fake yt-dlp first on PATH (pattern of search_youtube.cmake) answers a search at once and
# sleeps 3 s on every other call (play pipe, video -g resolve), the slow helper Johan's beach ball waited on.
#  1. a mem run finds the YouTube chip (online_chip scope=youtube) and, after `chip` Enter, the first result row (searchrow);
#  2. the real live SDL loop (dummy driver counted live, SELECTA_SDL_TEST_LIVE=1) clicks the chip, types the query, then double
#     clicks the row with the timed tokens d1/u1 then D1/U1 (D/U carry clicks=2, backend_sdl.c), quit 5 s later;
#  3. the run took the double click (online plays >= 1) and neither the shell pump nor a UI turn worked more than 200 ms
#     (pump_ms_max of apps/selecta/main.c, turn_ms_max of the desktop UI).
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
# The plain null output is clockless: its shell pump waits for every posted read (sel_engine_pump_reads, apps/selecta/main.c
# pump_turn), so the 3 s yt-dlp head read froze this run by design and never showed the live app. Paced null takes the
# real output's pump path, as dui-engine-thread-stall does.
set(ENV{SELECTA_NULL_PACED} 1)
set(ENV{SELECTA_SDL_TEST_TIMED} "m${cx},${cy}@1500 d1,${cx},${cy}@1550 u1,${cx},${cy}@1600 tchip@1700 kd@1800 m${x},${y}@3900 d1,${x},${y}@4000 u1,${x},${y}@4040 D1,${x},${y}@4100 U1,${x},${y}@4140 q@9000")
dui_run(o --db "${WORK}/library.db" --ui desktop --backend sdl --view search --canvas 2000x800 --stats)
# online_click plays a hit on clicks>=2 and counts it in the online line's plays= (not desktop double_clicks, the song-row counter)
if(NOT "${o}" MATCHES "online scope=youtube [^\n]* plays=([1-9][0-9]*)")
  message(FATAL_ERROR "the live run took no double click on the YouTube row (no online plays):\n${o}\nstderr:\n${o_err}")
endif()
# ui_gap_ms_max is no measure here: an idle live window sleeps to the next second boundary (desk_wait), so it reads 1000
# with no click at all. The work between two waits is: pump_ms_max (shell pump, engine commands) and turn_ms_max (UI turn less its poll).
foreach(key pump_ms_max turn_ms_max)
  if(NOT "${o}" MATCHES "${key}=([0-9]+)")
    message(FATAL_ERROR "no ${key} in:\n${o}")
  endif()
  set(${key} "${CMAKE_MATCH_1}")
  if(${key} GREATER 200)
    message(FATAL_ERROR "I1540-HANG: ${key}=${${key}} ms (want <= 200) after the double click on a YouTube row with a 3 s yt-dlp:\n${o}\nstderr:\n${o_err}")
  endif()
endforeach()
message(STATUS "youtube_dclick_stall_ok pump_ms_max=${pump_ms_max} turn_ms_max=${turn_ms_max}")
