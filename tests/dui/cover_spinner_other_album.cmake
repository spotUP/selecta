# dui-cover-spinner-other-album (NP-SPINNER-8C4F): the Now Playing cover spinner of a coverless song stays off while the album scrape pass
#   fetches OTHER albums. Johan, Mac build 11, 2026-12-04: "now playing in desktop mode shows a big spinner now".
#   Violated invariant: sel_library_cover_fetching answered from one global flag, set for every scrape GET, so the start-up album pass over
#   every coverless album spun the playing song's spinner for minutes. Now the flag carries the song the GET is for.
#   Fixture: two coverless tagged mp3s in different albums (nocover_hit "Scrape Hit", nocover_miss "Scrape Miss"). Demozoo off, so no song
#   turn ties the album pass to the playing song. SELECTA_SCRAPE_HOLD_MS keeps each album-pass GET (to a refused local port) in flight 5 s
#   while Now Playing shows nocover_miss: `fetching_seen` must be 0. Before the fix every held GET counted, so it was > 0.
#   Same harness and fixtures as dui-cover-download-spinner. -DSELECTA -DSONGS -DWORK -DSQLITE3
get_filename_component(HERE "${CMAKE_CURRENT_LIST_FILE}" DIRECTORY)
include("${HERE}/dui_run.cmake")
dui_require_sdl()
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}/music")
file(COPY "${HERE}/../library/fixtures/nocover_hit.mp3" "${HERE}/../library/fixtures/nocover_miss.mp3" DESTINATION "${WORK}/music")
set(song "${WORK}/music/nocover_miss.mp3")
set(db "${WORK}/library.db")
set(ENV{SELECTA_NET_ALLOW} "127.0.0.1")
foreach(v MB CAA ITUNES DZ)
  set(ENV{SELECTA_ART_${v}_URL} "http://127.0.0.1:1")
endforeach()
unset(ENV{SELECTA_ART_SCRAPE})
unset(ENV{SELECTA_SCRAPE_HOLD_MS})
set(common --ui desktop --backend mem --view nowplaying --canvas 1280x800 --clock fixed --stats --db "${db}")
file(WRITE "${WORK}/seed.txt" "wait 1\nexec LIBRARY_SCAN ${WORK}/music\nwait 8\n")
dui_run(seed ${common} --input "${WORK}/seed.txt")
file(WRITE "${WORK}/cfg/prefs.conf" "library.sync_stale_days=0\nart.demozoo=off\n")
file(WRITE "${WORK}/play.txt" "exec QUEUE_ADD \"${song}\"\nexec PLAY\nwait 600\nwait 600\n")

set(ENV{SELECTA_SCRAPE_HOLD_MS} 5000)
dui_run(o ${common} --input "${WORK}/play.txt")
unset(ENV{SELECTA_SCRAPE_HOLD_MS})
if(NOT "${o}" MATCHES "cover_spinner drawn=([0-9]+) slide_switches=([0-9]+) slide_of=([0-9]+) fetching_seen=([0-9]+)")
  message(FATAL_ERROR "no cover_spinner line in:\n${o}")
endif()
message(STATUS "other album held: drawn=${CMAKE_MATCH_1} fetching_seen=${CMAKE_MATCH_4}")
if(NOT CMAKE_MATCH_4 EQUAL 0)
  message(FATAL_ERROR "the album pass fetching other albums counted as this song's fetch: fetching_seen=${CMAKE_MATCH_4}, want 0")
endif()
message(STATUS "cover_spinner_other_album_ok")
