# Shared helper of the real dui-* shell tests: run selecta and fail on a non-zero exit.
#   dui_run(<out var> <args...>)  needs SELECTA and WORK; adds --output null --size 80x25 --config-dir <WORK>/cfg.
#   dui_stat(<out var> <stdout> <ui id> <key>) reads key=value from the `ui_stats id=<ui id>` line.
# I962: a test that needs the SDL desktop build reports SKIP (ctest SKIP_REGULAR_EXPRESSION in CMakeLists.txt), never a silent PASS.
# A macro, so the return() leaves the calling test script.
macro(dui_require_sdl)
  if(NOT SDL_BUILT)
    message("SELECTA_SKIP: needs the SDL desktop build (cmake -DSELECTA_UI_DESKTOP=ON, build dir build/sdl); not run on this build")
    return()
  endif()
endmacro()

function(dui_run outvar)
  file(MAKE_DIRECTORY "${WORK}")
  # I527: the sync-on-launch banner shifts the Library layout once the launch SOURCES reply arrives, and the fixtures hold
  # never-synced remote sources. Tests that are not about the banner start with it switched off (library.sync_stale_days=0);
  # a test that wants it sets DUI_SYNC_BANNER before calling dui_run.
  if(NOT DUI_SYNC_BANNER AND NOT EXISTS "${WORK}/cfg/prefs.conf")
    file(MAKE_DIRECTORY "${WORK}/cfg")
    file(WRITE "${WORK}/cfg/prefs.conf" "library.sync_stale_days=0\n")
  endif()
  execute_process(
    COMMAND "${SELECTA}" --output null --size 80x25 --config-dir "${WORK}/cfg" ${ARGN}
    OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE rc)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "selecta exited ${rc}\nargs: ${ARGN}\nstdout:\n${out}\nstderr:\n${err}")
  endif()
  # I906a: a site survey of the debug UI-wait guard sets SELECTA_LIB_UI_SITES_LOG=<file>; every run appends its stderr there.
  if(DEFINED ENV{SELECTA_LIB_UI_SITES_LOG} AND NOT "${err}" STREQUAL "")
    file(APPEND "$ENV{SELECTA_LIB_UI_SITES_LOG}" "=== ${ARGN}\n${err}\n")
  endif()
  set(${outvar} "${out}" PARENT_SCOPE)
  set(${outvar}_err "${err}" PARENT_SCOPE)
endfunction()

# CTFIX-D4F7: dui_offline_net(<network fixture work dir or "">) makes a Search run hermetic. A typed query fans out to every
# searchable source, and the helper-process sources (Mixcloud and Bandcamp through curl, SoundCloud and YouTube through yt-dlp,
# YouTube Music through curl) bypass SELECTA_NET_ALLOW/MAP, so without this a test reached the live sites and its quit waited
# on curl --max-time 20 / the yt-dlp alarm. Sets: the sel_net policy (127.0.0.1 only; with a fixture dir, the search hosts
# mapped to the net fixture as dui-search-station-click needs), SELECTA_YTMUSIC=0, SELECTA_YTDLP_DIRS=<none> (no Homebrew
# yt-dlp), and a fake curl and yt-dlp first on PATH that fail at once (curl -f exit 22, yt-dlp exit 1).
# Pattern: search_youtube.cmake / tests/net/ytdlp_site_curlsearch.cmake. Needs WORK.
function(dui_offline_net network)
  set(ENV{SELECTA_NET_ALLOW} "127.0.0.1")
  if(NOT "${network}" STREQUAL "")
    file(READ "${network}/port" port)
    string(STRIP "${port}" port)
    set(fx "http://127.0.0.1:${port}")
    set(ENV{SELECTA_NET_MAP} "www.modules.pl=${fx},radio.modules.pl=${fx},fixture.test=${fx},ia.search.test=${fx},rb.search.test=${fx},cc.search.test=${fx},jam.search.test=${fx}")
    set(ENV{SELECTA_ARCHIVEORG_BASE} "http://ia.search.test")
    set(ENV{SELECTA_RADIO_BROWSER} "http://rb.search.test")
    set(ENV{SELECTA_CCMIXTER_BASE} "http://cc.search.test")
    set(ENV{SELECTA_JAMENDO_API} "http://jam.search.test")
    set(ENV{SELECTA_JAMENDO_CLIENT_ID} "searchid1")
    set(ENV{SELECTA_MODULESPL_SITE} "http://www.modules.pl")
    unset(ENV{SELECTA_MIRROR})
    set(ENV{SELECTA_MIRRORS_MODULESPL} "http://www.modules.pl/modules/")
  endif()
  set(ENV{SELECTA_YTMUSIC} "0")
  set(ENV{SELECTA_YTDLP_DIRS} "${WORK}/offline-none")
  file(MAKE_DIRECTORY "${WORK}/offline-bin")
  file(WRITE "${WORK}/offline-bin/curl" "#!/bin/sh\nexit 22\n")
  file(WRITE "${WORK}/offline-bin/yt-dlp" "#!/bin/sh\nexit 1\n")
  file(CHMOD "${WORK}/offline-bin/curl" "${WORK}/offline-bin/yt-dlp" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
  set(ENV{PATH} "${WORK}/offline-bin:$ENV{PATH}")
endfunction()

# I678m: Your Library lists every registered source but local, synced or not. dui_registered_sources(<out var> <stdout of a
# --stats run>) returns that count, read from the registry through the last SOURCES reply (sources_rows counts local too).
# sources_listed is no count of sources: it sums every reply, and I1077c republishes SOURCES after each library write.
function(dui_registered_sources outvar out)
  if(NOT "${out}" MATCHES "sources_rows=([0-9]+)")
    message(FATAL_ERROR "no sources_rows field in:\n${out}")
  endif()
  if(CMAKE_MATCH_1 LESS 2)
    message(FATAL_ERROR "the last SOURCES listed ${CMAKE_MATCH_1} sources, the registry holds local and modland at least")
  endif()
  math(EXPR n "${CMAKE_MATCH_1} - 1")
  set(${outvar} "${n}" PARENT_SCOPE)
endfunction()

function(dui_stat outvar out ui key)
  # The key must start a field: "dirty_pixels" must not match the tail of "page_dirty_pixels=" (greedy [^\n]* took the last).
  if(NOT "${out}" MATCHES "ui_stats id=${ui} ([^\n]* )?${key}=([0-9a-f]+)")
    message(FATAL_ERROR "no ${key} for ui '${ui}' in:\n${out}")
  endif()
  set(${outvar} "${CMAKE_MATCH_2}" PARENT_SCOPE)
endfunction()

# I678i: the Library page (and its Composers rows) is retired; a composer's collection page opens from the Browse page's
# composer tile. dui_browse_composer_input(<out var> <prefix> <dump of a run of <prefix>topbar 2>) returns the input script that
# repeats <prefix> and opens the first composer tile (`browse <n>`, tile kind 1 on the `browse tile <n> <kind> <label>` lines).
function(dui_browse_composer_input outvar prefix dump)
  if(NOT "${dump}" MATCHES "browse tile ([0-9]+) 1 ")
    message(FATAL_ERROR "no composer tile on the Browse page:\n${dump}")
  endif()
  set(${outvar} "${prefix}topbar 2\nwait 3\nbrowse ${CMAKE_MATCH_1}\nwait 3\n" PARENT_SCOPE)
endfunction()
