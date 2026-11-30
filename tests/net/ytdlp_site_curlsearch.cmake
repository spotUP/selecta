# Row I285p-P3: SOURCE_SEARCH bandcamp and mixcloud through a fake curl (saved HTML and JSON) and a fake yt-dlp first on PATH (no network):
#  1. bandcamp: the page scan makes a track row (key bandcamp:<label>.bandcamp.com/track/<slug>) and an album row (format "Bandcamp
#     playlist"); a custom-domain hit and a bad slug are dropped; entities are decoded; curl got the encoded query and a user agent;
#  2. mixcloud: the API scan makes show rows (key mixcloud:<user>/<show>), skips the user object, reads artist and duration;
#  3. a failing curl (exit 22) ends in search_failed, not a hang;
#  4. a pasted album link as the query runs yt-dlp --flat-playlist, and the album entries (id numeric, url = track link) become rows.
# -DCLI=<selecta-cli> -DWORK=<scratch dir>
set(dir "${WORK}/ytdlp-site-curl")
file(REMOVE_RECURSE "${dir}")
file(MAKE_DIRECTORY "${dir}/bin")

file(WRITE "${dir}/bandcamp.html" "<html><ul class=\"result-items\">
<li class=\"searchresult data-search\"><div class=\"result-info\"><div class=\"heading\">
<a href=\"https://chipdude.bandcamp.com/track/rain-dance?from=search&amp;search_item_id=1\">Rain &amp; Dance
</a></div><div class=\"subhead\">
from Night Album
by Chip Dude
</div></div></li>
<li class=\"searchresult data-search\"><div class=\"result-info\"><div class=\"heading\">
<a href=\"https://chipdude.bandcamp.com/album/night-album?from=search\">Night Album</a></div>
<div class=\"subhead\">by Chip Dude</div></div></li>
<li class=\"searchresult data-search\"><div class=\"heading\"><a href=\"https://custom.example.com/track/x?from=search\">Custom</a></div>
<div class=\"subhead\">by Nobody</div></li>
<li class=\"searchresult data-search\"><div class=\"heading\"><a href=\"https://bad.bandcamp.com/track/it's?from=search\">Bad slug</a></div>
<div class=\"subhead\">by Nobody</div></li>
</ul></html>")

# The fixture is pretty-printed ("key": "...") like the live API since 2026-11-30 (MAC-MIXCLOUD-JAMENDO).
file(WRITE "${dir}/mixcloud.json" "{\"data\":[
{\"key\": \"/dj_one/deep-house-mix/\",\"name\": \"Deep \\\"House\\\" Mix \\u00e5\",\"tags\": [{\"key\": \"/genres/deep-house/\",\"url\": \"https://www.mixcloud.com/genres/deep-house/\",\"name\": \"Deep House\"}],\"user\": {\"key\": \"/dj_one/\",\"name\": \"DJ One\"},\"audio_length\": 3600},
{\"key\": \"/dj_one/\",\"name\": \"DJ One\"},
{\"key\": \"/dj-two/second-show/\",\"name\": \"Second Show\",\"user\": {\"key\": \"/dj-two/\",\"name\": \"DJ Two\"},\"audio_length\": 120}
]}")

# curl: log argv, answer by URL, exit 22 for any other (and for everything while ${dir}/fail exists).
file(WRITE "${dir}/bin/curl" "#!/bin/sh
for a in \"$@\"; do printf '%s\\n' \"$a\" >> \"${dir}/curl.log\"; done
[ -f \"${dir}/fail\" ] && exit 22
case \" $* \" in
  *bandcamp.com/search?q=chip%20dream*) exec cat \"${dir}/bandcamp.html\";;
  *api.mixcloud.com/search/?q=deep%20house*) exec cat \"${dir}/mixcloud.json\";;
esac
exit 22
")
file(CHMOD "${dir}/bin/curl" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
# yt-dlp: only the album import (flat entries carry numeric ids and the track url).
file(WRITE "${dir}/bin/yt-dlp" "#!/bin/sh
for a in \"$@\"; do printf '%s\\n' \"$a\" >> \"${dir}/argv.log\"; done
echo '{\"entries\":[{\"id\":\"111\",\"title\":\"Album One\",\"uploader\":\"Chip Dude\",\"url\":\"https://chipdude.bandcamp.com/track/album-one\"},{\"id\":\"222\",\"title\":\"Elsewhere\",\"url\":\"https://custom.example.com/track/x\"}]}'
")
file(CHMOD "${dir}/bin/yt-dlp" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
set(ENV{SELECTA_CACHE_DIR} "${dir}/cache")
set(ENV{SELECTA_YTDLP_DIRS} "${dir}/none") # hermetic: no real Homebrew yt-dlp
set(db "${dir}/search.db")
set(realpath "$ENV{PATH}")
set(ENV{PATH} "${dir}/bin:${realpath}")

function(need what text pattern)
  if(NOT "${text}" MATCHES "${pattern}")
    message(FATAL_ERROR "I285p-P3 ${what}: no match for '${pattern}'\n${text}")
  endif()
endfunction()

function(run_script name body)
  file(WRITE "${dir}/${name}.sel" "${body}")
  execute_process(COMMAND "${CLI}" script "${dir}/${name}.sel" --db "${db}"
    OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc TIMEOUT 60)
  set(raw "${o}${e}")
  message(STATUS "${raw}")
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "I285p-P3: script ${name} rc=${rc}\n${raw}")
  endif()
  set(raw "${raw}" PARENT_SCOPE)
endfunction()

# 1. Bandcamp.
run_script(bc "SOURCE_SEARCH bandcamp \"chip dream\"\n@search_wait\n@source_search\n@source_stats bandcamp\n")
need("bandcamp track row" "${raw}" "bandcamp:chipdude.bandcamp.com/track/rain-dance")
need("bandcamp album row" "${raw}" "bandcamp:chipdude.bandcamp.com/album/night-album")
need("bandcamp title decoded" "${raw}" "Rain & Dance")
need("bandcamp artist" "${raw}" "Chip Dude")
need("bandcamp album tag" "${raw}" "Night Album")
need("bandcamp playlist format" "${raw}" "Bandcamp playlist")
need("bandcamp done count" "${raw}" "search_done[^\n]*2")
if(raw MATCHES "custom\\.example|it's")
  message(FATAL_ERROR "I285p-P3: a foreign or unsafe hit became a row\n${raw}")
endif()
file(READ "${dir}/curl.log" clog)
need("curl agent" "${clog}" "Mozilla")

# 2. Mixcloud.
file(REMOVE "${dir}/curl.log")
run_script(mx "SOURCE_SEARCH mixcloud \"deep house\"\n@search_wait\n@source_search\n@source_stats mixcloud\n")
need("mixcloud row one" "${raw}" "mixcloud:dj_one/deep-house-mix")
need("mixcloud row two" "${raw}" "mixcloud:dj-two/second-show")
need("mixcloud title decoded" "${raw}" "Deep [^\n]*House[^\n]*Mix [^\n]*å")
need("mixcloud artist" "${raw}" "DJ One")
need("mixcloud duration" "${raw}" "SRC_DURATION=3600")
if(raw MATCHES "mixcloud:genres/")
  message(FATAL_ERROR "MAC-ONLINE-SEARCH-LIVE: a genre tag of a show became a row\n${raw}")
endif()
need("mixcloud done count" "${raw}" "search_done[^\n]*2")
if(raw MATCHES "mixcloud:dj_one/ ")
  message(FATAL_ERROR "I285p-P3: the user object became a row\n${raw}")
endif()
file(READ "${dir}/curl.log" clog)
need("mixcloud api url" "${clog}" "api.mixcloud.com/search/\\?q=deep%20house&type=cloudcast")

# 3. curl fails: search_failed.
file(WRITE "${dir}/fail" "x")
run_script(fail "SOURCE_SEARCH mixcloud \"deep house\"\n@search_wait\n@source_search\n")
need("failed search" "${raw}" "search_failed")
file(REMOVE "${dir}/fail")

# 4. Album link as the query: yt-dlp flat playlist, entries carry the track link.
run_script(al "SOURCE_SEARCH bandcamp \"https://chipdude.bandcamp.com/album/night-album\"\n@search_wait\n@source_search\n")
need("album row from the link" "${raw}" "bandcamp:chipdude.bandcamp.com/track/album-one")
if(raw MATCHES "custom\\.example")
  message(FATAL_ERROR "I285p-P3: a foreign album entry became a row\n${raw}")
endif()
file(READ "${dir}/argv.log" argv)
need("album helper command" "${argv}" "--flat-playlist\nhttps://chipdude.bandcamp.com/album/night-album")

file(REMOVE_RECURSE "${dir}")
message(STATUS "ytdlp_site_curlsearch_ok")
