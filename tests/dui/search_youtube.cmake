# dui-search-youtube (I285c): the desktop Search page has a YouTube source chip (the plugin's SRC_SEARCHABLE row, no UI change per
# source), a click + typed query sends SOURCE_SEARCH youtube, and the helper state reaches the UI in the SOURCES rows.
# No network: a fake yt-dlp first on PATH (pattern of tests/net/youtube_search.cmake). -DSELECTA -DSONGS -DWORK
#  1. yt-dlp answers (2 playable entries): scope=youtube rows=2 and no install hint;
#  2. no yt-dlp on PATH: the search fails, the engine republishes the SOURCES row with state=missing, and the page draws
#     the install hint (online_hint "yt-dlp not found...") in place of the result list.
get_filename_component(HERE "${CMAKE_CURRENT_LIST_FILE}" DIRECTORY)
include("${HERE}/dui_run.cmake")
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}/bin")
file(WRITE "${WORK}/bin/yt-dlp" "#!/bin/sh
echo '{\"entries\":[{\"id\":\"aaaaaaaaaaa\",\"title\":\"Chip Dream\",\"uploader\":\"up_one\",\"duration\":10},{\"id\":\"bbbbbbbbbbb\",\"title\":\"Second\",\"channel\":\"ch_two\"}]}'
")
file(CHMOD "${WORK}/bin/yt-dlp" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
set(ENV{SELECTA_CACHE_DIR} "${WORK}/cache")
set(ENV{SELECTA_YTDLP_DIRS} "${WORK}/none") # hermetic: no real Homebrew yt-dlp
set(ENV{SELECTA_YTMUSIC} "0") # I285j: no live YouTube Music call
set(ENV{SELECTA_NET_ALLOW} "127.0.0.1") # I285d: block every other fan-out source (AmigaRemix, Aminet, AMP, ccMixter, Modules.pl, Radio Browser, RKO), as dui-search does
set(base_path "/usr/bin:/bin")
if(EXISTS "/usr/bin/yt-dlp" OR EXISTS "/bin/yt-dlp")
  message(FATAL_ERROR "SELECTA_SKIP: a real yt-dlp sits in the system path")
endif()

function(sy_run outvar path input)
  set(ENV{PATH} "${path}")
  file(REMOVE_RECURSE "${WORK}/cfg")
  file(REMOVE "${WORK}/library.db")
  file(WRITE "${WORK}/in.txt" "${input}")
  dui_run(o --db "${WORK}/library.db" --ui desktop --backend mem --view search --canvas 2000x800 --clock fixed --stats
    --input "${WORK}/in.txt")
  set(${outvar} "${o}" PARENT_SCOPE)
endfunction()

# Find the chip by the scope key the dump names (never by index: sources add chips).
sy_run(base "${base_path}" "wait 300\n")
if(NOT "${base}" MATCHES "online_chip [0-9]+ (-?[0-9]+) (-?[0-9]+) ([0-9]+) ([0-9]+) scope=youtube\n")
  message(FATAL_ERROR "I285c: no youtube online_chip on the Search page:\n${base}")
endif()
math(EXPR cx "${CMAKE_MATCH_1} + ${CMAKE_MATCH_3} / 2")
math(EXPR cy "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4} / 2")
set(typed "wait 300\nmove ${cx} ${cy}\nclick ${cx} ${cy}\nwait 20\nkey c\nkey h\nkey i\nkey p\nkey enter\n")
foreach(i RANGE 1 5)
  string(APPEND typed "wait 100\n")
endforeach()

sy_run(found "${WORK}/bin:${base_path}" "${typed}")
if(NOT "${found}" MATCHES "online scope=youtube searches=([0-9]+) rows=2 ")
  message(FATAL_ERROR "I285c: expected scope=youtube rows=2:\n${found}")
endif()
if("${found}" MATCHES "online_hint [^\n]+")
  message(FATAL_ERROR "I285c: the install hint must not show while yt-dlp answers:\n${found}")
endif()

sy_run(missing "${base_path}" "${typed}")
if(NOT "${missing}" MATCHES "online_hint yt-dlp not found")
  message(FATAL_ERROR "I285c: no install hint with yt-dlp missing:\n${missing}")
endif()
# Real yt-dlp takes 11-15 s: past the 12 s fan-out cap a chip search used to land failed ("No results", the empty page).
file(MAKE_DIRECTORY "${WORK}/slowbin")
file(WRITE "${WORK}/slowbin/yt-dlp" "#!/bin/sh
sleep 14
echo '{\"entries\":[{\"id\":\"aaaaaaaaaaa\",\"title\":\"Chip Dream\",\"uploader\":\"up_one\",\"duration\":10}]}'
")
file(CHMOD "${WORK}/slowbin/yt-dlp" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
sy_run(slow "${WORK}/slowbin:${base_path}" "${typed}")
if(NOT "${slow}" MATCHES "online scope=youtube searches=([0-9]+) rows=1 ")
  message(FATAL_ERROR "I285c: a 14 s yt-dlp search must still land its row:\n${slow}")
endif()
# I285d: the same 14 s yt-dlp inside the All-sources fan-out (no chip): its own cap, so YouTube still lands its row, never Failed.
set(all "wait 300\nkey c\nkey h\nkey i\nkey p\nkey enter\n")
foreach(i RANGE 1 5)
  string(APPEND all "wait 100\n")
endforeach()
sy_run(fan "${WORK}/slowbin:${base_path}" "${all}")
if(NOT "${fan}" MATCHES "search_section [0-9]+ rows=1 From YouTube")
  message(FATAL_ERROR "I285d: the fan-out must land the 14 s YouTube section with its row:\n${fan}")
endif()
# The chip clicked over the shown All results only filters (I1224), no new query: the fan-out's YouTube section must already hold its row
# (a 12 s cap landed it failed, so the chip showed nothing for a 14 s search such as "music", while 4 s "mu" worked).
sy_run(chip "${WORK}/slowbin:${base_path}" "${all}move ${cx} ${cy}\nclick ${cx} ${cy}\nwait 100\n")
if(NOT "${chip}" MATCHES "search_section [0-9]+ rows=1 From YouTube")
  message(FATAL_ERROR "I285d: the YouTube chip over the fan-out results must show the landed 14 s row:\n${chip}")
endif()
message(STATUS "search_youtube_ok")
