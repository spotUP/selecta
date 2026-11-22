# Row I285a: SOURCE_SEARCH youtube through a fake yt-dlp first on PATH (no network):
#  1. the engine command asks the plugin, which runs `yt-dlp --dump-single-json --flat-playlist ytsearch25:<query>` (argv log);
#     the answer has 3 entries, one a channel (id not 11 characters) = 2 rows (key youtube:<id>) and a done event with 2;
#  2. sentinel SOURCESEARCH runs>=1; a query with a quote reaches the helper as ONE argument;
#  3. no yt-dlp on PATH: search_failed.
# -DCLI=<selecta-cli> -DWORK=<scratch dir>
set(dir "${WORK}/yt-search")
file(REMOVE_RECURSE "${dir}")
file(MAKE_DIRECTORY "${dir}/bin")
file(WRITE "${dir}/bin/yt-dlp" "#!/bin/sh
for a in \"$@\"; do printf '%s\\n' \"$a\" >> \"${dir}/argv.log\"; done
echo '{\"entries\":[{\"id\":\"aaaaaaaaaaa\",\"title\":\"Chip Dream\",\"uploader\":\"up_one\",\"duration\":10},{\"id\":\"UCchannel\",\"title\":\"A channel\"},{\"id\":\"bbbbbbbbbbb\",\"title\":\"Second\",\"uploader\":null,\"channel\":\"ch_two\"}]}'
")
file(CHMOD "${dir}/bin/yt-dlp" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
set(ENV{SELECTA_CACHE_DIR} "${dir}/cache")
set(db "${dir}/search.db")

function(need what text pattern)
  if(NOT "${text}" MATCHES "${pattern}")
    message(FATAL_ERROR "I285a ${what}: no match for '${pattern}'\n${text}")
  endif()
endfunction()

set(realpath "$ENV{PATH}")
set(ENV{PATH} "${dir}/bin:${realpath}")
file(WRITE "${dir}/s.sel" "SOURCE_SEARCH youtube \"it's chip\"\n@search_wait\n@source_search\n")
execute_process(COMMAND "${CLI}" script "${dir}/s.sel" --db "${db}"
  OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc TIMEOUT 60)
set(raw "${o}${e}")
message(STATUS "${raw}")
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "I285a: script rc=${rc}\n${raw}")
endif()
need("sentinel: the search ran" "${raw}" "SOURCESEARCH runs=[1-9]")
need("row one" "${raw}" "youtube:aaaaaaaaaaa")
need("row two" "${raw}" "youtube:bbbbbbbbbbb")
need("done with the filtered count" "${raw}" "search_done[^\n]*2")
if(raw MATCHES "UCchannel")
  message(FATAL_ERROR "I285a: a non-video entry became a row\n${raw}")
endif()
file(READ "${dir}/argv.log" argv)
need("helper command" "${argv}" "--dump-single-json\n--flat-playlist\nytsearch25:it's chip\n")

set(ENV{PATH} "/usr/bin:/bin")
file(WRITE "${dir}/m.sel" "SOURCE_SEARCH youtube chip\n@search_wait\n")
execute_process(COMMAND "${CLI}" script "${dir}/m.sel" --db "${db}"
  OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc TIMEOUT 60)
need("missing yt-dlp" "${o}${e}" "search_failed")
file(REMOVE_RECURSE "${dir}")
message(STATUS "youtube_search_ok")
