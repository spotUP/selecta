# Row I285p-P2: the SoundCloud and Vimeo sources over the shared yt-dlp runner, through a fake yt-dlp first on PATH (no network):
#  1. SOURCE_SEARCH soundcloud "<q>" runs `yt-dlp --dump-single-json --flat-playlist scsearch25:<q>` and turns webpage_url entries
#     into rows soundcloud:soundcloud.com/<user>/<track> with the `track` title, the `artist`, the album and the rounded duration
#     (fractional 308.6 -> 309); an entry with a hostile url (quote, other host) is no row;
#  2. a pasted soundcloud.com set URL imports as a list (the helper gets https://soundcloud.com/<user>/sets/<name> as ONE argument);
#  3. Vimeo: a search that is no link answers no rows and never runs yt-dlp; a pasted vimeo.com/<id> link is ONE row
#     vimeo:vimeo.com/<id>; a pasted showcase URL is imported as a list;
#  4. I285p-P4 (design section 4): the last `thumbnails[].url` of a search entry is stored as the row's cover URL, and the art step
#     fetches it from the local fixture as the song's cover.
# -DCLI=<selecta-cli> -DWORK=<net fixture work dir>
set(dir "${WORK}/ytdlp-sites")
file(REMOVE_RECURSE "${dir}")
file(MAKE_DIRECTORY "${dir}/bin")
file(WRITE "${dir}/bin/yt-dlp" "#!/bin/sh
for a in \"$@\"; do printf '%s\\n' \"$a\" >> \"${dir}/argv.log\"; done
case \" $* \" in *\" -o - \"*) exit 1;; esac
case \" $* \" in
*vimeo.com*) echo '{\"entries\":[{\"id\":\"111\",\"title\":\"Vim A\",\"uploader\":\"vu\",\"url\":\"https://vimeo.com/111\",\"duration\":61},{\"id\":\"222\",\"title\":\"Vim B\",\"url\":\"https://vimeo.com/222\"}]}';;
*) echo '{\"entries\":[{\"id\":\"1\",\"title\":\"Full Title\",\"track\":\"Tune One\",\"artist\":\"Real Artist\",\"album\":\"Album X\",\"uploader\":\"up\",\"duration\":308.6,\"thumbnails\":[{\"url\":\"http://yt.thumb.test/small.jpg\",\"height\":90},{\"height\":720,\"url\":\"http://yt.thumb.test/site/cover.jpg\"}],\"webpage_url\":\"https://soundcloud.com/some-user/tune-one?in=x\"},{\"id\":\"2\",\"title\":\"Plain\",\"uploader\":\"upl\",\"url\":\"https://soundcloud.com/user2/plain\"},{\"id\":\"3\",\"title\":\"Bad\",\"webpage_url\":\"https://soundcloud.com/u/a'\\''b\"},{\"id\":\"4\",\"title\":\"Other host\",\"webpage_url\":\"https://evil.example/u/t\"}]}';;
esac
")
file(CHMOD "${dir}/bin/yt-dlp" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
set(ENV{SELECTA_CACHE_DIR} "${dir}/cache")
set(ENV{SELECTA_YTDLP_DIRS} "${dir}/none") # hermetic: no real Homebrew yt-dlp
set(ENV{PATH} "${dir}/bin:$ENV{PATH}")
set(db "${dir}/s.db")

function(need what text pattern)
  if(NOT "${text}" MATCHES "${pattern}")
    message(FATAL_ERROR "I285p-P2 ${what}: no match for '${pattern}'\n${text}")
  endif()
endfunction()

function(run_search src query out)
  file(REMOVE "${dir}/argv.log")
  file(WRITE "${dir}/q.sel" "SOURCE_SEARCH ${src} \"${query}\"\n@search_wait\n@source_search\n")
  execute_process(COMMAND "${CLI}" script "${dir}/q.sel" --db "${db}"
    OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc TIMEOUT 60)
  message(STATUS "${o}${e}")
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "I285p-P2: script rc=${rc} (${src} ${query})\n${o}${e}")
  endif()
  set(${out} "${o}${e}" PARENT_SCOPE)
endfunction()

run_search(soundcloud "chip tune" raw)
need("row one" "${raw}" "soundcloud:soundcloud.com/some-user/tune-one")
need("row two" "${raw}" "soundcloud:soundcloud.com/user2/plain")
need("track title" "${raw}" "Tune One")
need("artist field" "${raw}" "Real Artist")
need("album" "${raw}" "SRC_ALBUM=\"?Album X")
need("rounded duration" "${raw}" "SRC_DURATION=309")
need("done count" "${raw}" "search_done[^\n]*2")
if(raw MATCHES "evil.example|a'b")
  message(FATAL_ERROR "I285p-P2: a hostile entry became a row\n${raw}")
endif()
file(READ "${dir}/argv.log" argv)
need("helper command" "${argv}" "--dump-single-json\n--flat-playlist\nscsearch25:chip tune\n")

# 4. the cover URL the search stored is fetched by the art step (local fixture, no Demozoo)
#    (its own /site/cover.jpg: youtube-thumb counts the /vi/<id>/ requests in the shared fixture log)
file(READ "${WORK}/port" port)
string(STRIP "${port}" port)
set(ENV{SELECTA_NET_ALLOW} "127.0.0.1")
set(ENV{SELECTA_NET_MAP} "yt.thumb.test=http://127.0.0.1:${port},hippoplayer.se=http://127.0.0.1:${port}")
set(ENV{SELECTA_ART_DZ_URL} "http://hippoplayer.se")
unset(ENV{SELECTA_ART_SCRAPE})
file(MAKE_DIRECTORY "${dir}/empty")
execute_process(COMMAND "${CLI}" library scan --db "${db}" --demozoo "soundcloud:soundcloud.com/some-user/tune-one" "${dir}/empty"
  OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc TIMEOUT 60)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "I285p-P4: library scan --demozoo rc=${rc}\n${o}${e}")
endif()
need("cover from thumbnails" "${o}" "demozoo_shots=1 ")

run_search(soundcloud "https://soundcloud.com/some-user/sets/my-set?si=1" raw)
file(READ "${dir}/argv.log" argv)
need("set import url" "${argv}" "--flat-playlist\nhttps://soundcloud.com/some-user/sets/my-set\n")
need("set import rows" "${raw}" "soundcloud:soundcloud.com/some-user/tune-one")

run_search(vimeo "some words" raw)
if(EXISTS "${dir}/argv.log")
  message(FATAL_ERROR "I285p-P2: vimeo ran yt-dlp for a text search\n${raw}")
endif()
run_search(vimeo "https://vimeo.com/123456" raw)
need("vimeo single row" "${raw}" "vimeo:vimeo.com/123456")
if(EXISTS "${dir}/argv.log")
  message(FATAL_ERROR "I285p-P2: vimeo ran yt-dlp for a single video link\n${raw}")
endif()
run_search(vimeo "https://vimeo.com/showcase/987" raw)
file(READ "${dir}/argv.log" argv)
need("showcase url" "${argv}" "--flat-playlist\nhttps://vimeo.com/showcase/987\n")
need("vimeo list rows" "${raw}" "vimeo:vimeo.com/111")
need("vimeo list second" "${raw}" "vimeo:vimeo.com/222")

file(REMOVE_RECURSE "${dir}")
message(STATUS "ytdlp_sites_ok")
