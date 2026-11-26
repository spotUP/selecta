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
case \" $* \" in *\" -o - \"*) exit 1;; esac
echo '{\"entries\":[{\"id\":\"aaaaaaaaaaa\",\"title\":\"Chip Dream\",\"uploader\":\"up_one\",\"duration\":10},{\"id\":\"UCchannel\",\"title\":\"A channel\"},{\"id\":\"bbbbbbbbbbb\",\"title\":\"Second\",\"uploader\":null,\"channel\":\"ch_two\"},{\"id\":\"ggggggggggg\",\"title\":\"Cool Artist - Nice Song (Official Video) [HD]\",\"uploader\":\"Some Channel\"}]}'
")
file(CHMOD "${dir}/bin/yt-dlp" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
# I285j: the YouTube Music call goes through curl; this fake one fails (fallback to ytsearch) until ${dir}/ytm.json exists, then
# answers it. Rows: a song with an escaped quote, a song without artist run, a row without flexColumns (skipped).
file(WRITE "${dir}/bin/curl" "#!/bin/sh
for a in \"$@\"; do printf '%s\\n' \"$a\" >> \"${dir}/curl.log\"; done
case \" $* \" in *EgeKAQQ*) [ -f \"${dir}/ytm-pl.json\" ] && exec cat \"${dir}/ytm-pl.json\"; exit 22;; esac
[ -f \"${dir}/ytm.json\" ] && exec cat \"${dir}/ytm.json\"
exit 22
")
file(CHMOD "${dir}/bin/curl" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
set(ENV{SELECTA_CACHE_DIR} "${dir}/cache")
set(ENV{SELECTA_YTDLP_DIRS} "${dir}/none") # hermetic: no real Homebrew yt-dlp
set(db "${dir}/search.db")

function(need what text pattern)
  if(NOT "${text}" MATCHES "${pattern}")
    message(FATAL_ERROR "I285a ${what}: no match for '${pattern}'\n${text}")
  endif()
endfunction()

set(realpath "$ENV{PATH}")
set(ENV{PATH} "${dir}/bin:${realpath}")
file(WRITE "${dir}/s.sel" "SOURCE_SEARCH youtube \"it's chip\"\n@search_wait\n@source_search\n@source_stats youtube\n")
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
need("done with the filtered count" "${raw}" "search_done[^\n]*3")
need("fallback title cleaned" "${raw}" "Nice Song")
if(raw MATCHES "Official Video|\\[HD\\]")
  message(FATAL_ERROR "I285j: noise left in a fallback title\n${raw}")
endif()
if(raw MATCHES "UCchannel")
  message(FATAL_ERROR "I285a: a non-video entry became a row\n${raw}")
endif()
need("helper counter and state" "${raw}" "SOURCESTATS youtube known=1 helper_runs=1 state=ok")
file(READ "${dir}/argv.log" argv)
need("helper command" "${argv}" "--dump-single-json\n--flat-playlist\nytsearch25:it's chip\n")

# I285j: fallback cleaning (the fake yt-dlp above answered titles "Chip Dream", "Second"; checked via a second answer).
# YouTube Music answer: the music rows replace ytsearch and yt-dlp is not run (helper_runs=0).
file(WRITE "${dir}/ytm.json" "{\"contents\":[{\"musicResponsiveListItemRenderer\":{\"overlay\":{\"videoId\":\"mmmmmmmmmmm\"},\"flexColumns\":[{\"musicResponsiveListItemFlexColumnRenderer\":{\"text\":{\"runs\":[{\"text\":\"Song \\\"One\\\" \\u00e5\"}]}}},{\"musicResponsiveListItemFlexColumnRenderer\":{\"text\":{\"runs\":[{\"text\":\"Artist One\"},{\"text\":\" \\u2022 \"},{\"text\":\"Album One\"},{\"text\":\" \\u2022 \"},{\"text\":\"3:45\"}]}}}],\"menu\":{\"text\":\"Shuffle play\"},\"playlistItemData\":{\"videoId\":\"mmmmmmmmmmm\"}}},{\"musicResponsiveListItemRenderer\":{\"menu\":{}}},{\"musicResponsiveListItemRenderer\":{\"overlay\":{\"videoId\":\"nnnnnnnnnnn\"},\"flexColumns\":[{\"x\":{\"text\":{\"runs\":[{\"text\":\"Song Two\"}]}}},{\"x\":{\"text\":{\"runs\":[{\"text\":\"Artist Two\"}]}}}],\"menu\":{}}}]}")
file(REMOVE "${dir}/argv.log")
file(WRITE "${dir}/m.sel" "SOURCE_SEARCH youtube \"x\"\n@search_wait\n@source_search\n@source_stats youtube\n")
execute_process(COMMAND "${CLI}" script "${dir}/m.sel" --db "${db}"
  OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc TIMEOUT 60)
set(raw "${o}${e}")
need("music row one" "${raw}" "youtube:mmmmmmmmmmm")
need("music row two" "${raw}" "youtube:nnnnnnnnnnn")
need("music title decoded" "${raw}" "Song [^\n]*One[^\n]*å")
need("music artist" "${raw}" "Artist One")
need("music done count" "${raw}" "search_done[^\n]*2")
need("no helper run" "${raw}" "helper_runs=0")
# I285j2: album and duration (3:45 = 225 s) reach the hit tags; the row without them carries an empty album and 0.
need("music album" "${raw}" "SRC_ALBUM=\"?Album One")
need("music duration" "${raw}" "SRC_DURATION=225")
if(EXISTS "${dir}/argv.log")
  message(FATAL_ERROR "I285j: yt-dlp ran although the music search answered")
endif()
# I285j2: the same query again lands the stored hits first (search cache reload), network search behind it: album and duration
# survive the cache blob too. The curl fake now fails, so the cached rows are what is left.
file(REMOVE "${dir}/ytm.json")
execute_process(COMMAND "${CLI}" script "${dir}/m.sel" --db "${db}"
  OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc TIMEOUT 60)
set(raw "${o}${e}")
need("cached album" "${raw}" "SRC_ALBUM=\"?Album One")
need("cached duration" "${raw}" "SRC_DURATION=225")

# I285k step 2: the second (playlists filter) request adds playlist hits flagged by the format; the "Playlist" label and the song
# count run are not the artist; a row without a VL browseId is skipped. Cached again, the flag survives (format string in the blob).
file(WRITE "${dir}/ytm.json" "{\"contents\":[{\"musicResponsiveListItemRenderer\":{\"overlay\":{\"videoId\":\"mmmmmmmmmmm\"},\"flexColumns\":[{\"a\":{\"text\":{\"runs\":[{\"text\":\"Song One\"}]}}},{\"a\":{\"text\":{\"runs\":[{\"text\":\"Artist One\"}]}}}],\"menu\":{}}}]}")
file(WRITE "${dir}/ytm-pl.json" "{\"contents\":[{\"musicResponsiveListItemRenderer\":{\"navigationEndpoint\":{\"browseEndpoint\":{\"browseId\":\"VLPLabc_123-x\"}},\"flexColumns\":[{\"a\":{\"text\":{\"runs\":[{\"text\":\"Chip Mix\"}]}}},{\"a\":{\"text\":{\"runs\":[{\"text\":\"Playlist\"},{\"text\":\" \\u2022 \"},{\"text\":\"Some Curator\"},{\"text\":\" \\u2022 \"},{\"text\":\"12 songs\"}]}}}],\"menu\":{}}}]}")
execute_process(COMMAND "${CLI}" script "${dir}/m.sel" --db "${dir}/pl.db"
  OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc TIMEOUT 60)
set(raw "${o}${e}")
need("playlist hit row" "${raw}" "youtube:PLabc_123-x")
need("playlist hit format" "${raw}" "YouTube playlist")
need("playlist hit artist" "${raw}" "Some Curator")
need("song row still there" "${raw}" "youtube:mmmmmmmmmmm")
need("done count songs plus playlist" "${raw}" "search_done[^\n]*2")
file(READ "${dir}/curl.log" curllog)
need("playlists filter request" "${curllog}" "EgeKAQQoAEABagwQDhAKEAMQBBAJEAU=")
file(REMOVE "${dir}/ytm.json" "${dir}/ytm-pl.json")
execute_process(COMMAND "${CLI}" script "${dir}/m.sel" --db "${dir}/pl.db"
  OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc TIMEOUT 60)
need("cached playlist hit" "${o}${e}" "youtube:PLabc_123-x[^\n]*YouTube playlist|YouTube playlist[^\n]*youtube:PLabc_123-x")

# I285b: OPEN of a pasted youtube.com / youtu.be link resolves through the helper (-g, the id), counted by STREAMSOURCE; the
# stream itself (a dead local port) fails after the resolve, which is not what this row checks.
foreach(link "https://www.youtube.com/watch?v=ccccccccccc&t=5" "https://youtu.be/ddddddddddd?si=x" "https://music.youtube.com/watch?v=eeeeeeeeeee")
  file(REMOVE "${dir}/argv.log")
  file(WRITE "${dir}/o.sel" "PREF_SET sources.youtube_video off\nOPEN ${link}\n@sleep 300\n@stream_source\n@source_stats youtube\n")
  execute_process(COMMAND "${CLI}" script "${dir}/o.sel" --db "${db}"
    OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc TIMEOUT 60)
  need("resolve ran for ${link}" "${o}${e}" "STREAMSOURCE resolves=1")
  need("helper runs counted" "${o}${e}" "SOURCESTATS youtube known=1 helper_runs=1 ")
  file(READ "${dir}/argv.log" argv)
  need("resolve argv" "${argv}" "-o\n-\n[c-e]+\n")
endforeach()

set(ENV{PATH} "/usr/bin:/bin")
set(ENV{SELECTA_YTMUSIC} "0") # no live network call
file(WRITE "${dir}/m.sel" "SOURCE_SEARCH youtube chip\n@search_wait\n")
execute_process(COMMAND "${CLI}" script "${dir}/m.sel" --db "${db}"
  OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc TIMEOUT 60)
need("missing yt-dlp" "${o}${e}" "search_failed")
need("missing state" "${o}${e}" "yt-dlp not found")

# I285c: a Finder-launched app has PATH=/usr/bin:/bin; yt-dlp is found through the appended Homebrew dirs (here the fake dir).
set(ENV{SELECTA_YTDLP_DIRS} "${dir}/bin")
execute_process(COMMAND "${CLI}" script "${dir}/m.sel" --db "${db}"
  OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc TIMEOUT 60)
need("found through the extra dirs" "${o}${e}" "youtube:aaaaaaaaaaa")
file(REMOVE_RECURSE "${dir}")
message(STATUS "youtube_search_ok")
