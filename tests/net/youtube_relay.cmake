# Row I285i: `selecta-cli ytrelay` serves the youtube source's play pipe over HTTP for the Amiga.
#  1. GET /yt/<id>.mp3 answers 200 with the fake yt-dlp's bytes (the song), and the helper got `-o -` and the id;
#  2. ?start=5 reaches the pipe as `--download-sections *5-` (the same seek path as the Mac);
#  3. a bad path answers 404, a failing yt-dlp 502 (never an empty 200);
#  4. the shared key (Johan 2026-11-24): no key or a wrong one answers 403, and the key never reaches the relay's log;
#  6. I285p-P8, the generalised shape: /s/youtube/<id>.mp3 (the /yt/ alias stays), a percent-encoded path decodes before the pipe,
#     /s/<source>/search, and an unknown source, a non-streams source or a malformed source id answer 404.
#  5. /yt/search answers the source's own search (fake yt-dlp JSON) as "path TAB title TAB artist ..." lines.
# The relay binds port 0 (any free port) and prints it, so parallel runs never clash.
# -DCLI=<selecta-cli> -DWORK=<scratch dir> -DSONG=<a .mod>
set(dir "${WORK}/yt-relay")
file(REMOVE_RECURSE "${dir}")
file(MAKE_DIRECTORY "${dir}/bin")
set(ENV{SELECTA_CACHE_DIR} "${dir}/cache")
set(ENV{SELECTA_YTDLP_DIRS} "${dir}/none") # test hook: no ffmpeg step, the pipe's bytes pass through
set(ENV{PATH} "${dir}/bin:$ENV{PATH}")
set(ENV{SELECTA_YTMUSIC} "0") # search goes straight to the fake yt-dlp, no YouTube Music request
set(ENV{TMPDIR} "${dir}/tmp")
file(MAKE_DIRECTORY "${dir}/tmp")
set(key "relay-test-key")

file(WRITE "${dir}/bin/yt-dlp" "#!/bin/sh
for a in \"$@\"; do printf '%s\\n' \"$a\" >> \"${dir}/argv.log\"; done
case \"$*\" in *fffffffffff*) exit 1;; *dump-single-json*) echo '{\"entries\":[{\"id\":\"aaaaaaaaaaa\",\"title\":\"Chip Dream\",\"uploader\":\"up_one\",\"duration\":10},{\"id\":\"bbbbbbbbbbb\",\"title\":\"Second\",\"uploader\":\"up_two\"}]}'; exit 0;; esac
cat '${SONG}'
")
file(CHMOD "${dir}/bin/yt-dlp" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)

# The relay runs until killed: start it in the background through sh, its pid in a file.
execute_process(COMMAND sh -c "'${CLI}' ytrelay --port 0 --key '${key}' > '${dir}/relay.log' 2>&1 & echo $! > '${dir}/relay.pid'")
execute_process(COMMAND sh -c "i=0; while [ $i -lt 300 ] && ! grep -q ytrelay_port '${dir}/relay.log'; do sleep 0.1; i=$((i+1)); done")
file(READ "${dir}/relay.log" log)
if(NOT log MATCHES "ytrelay_port=([0-9]+)")
  execute_process(COMMAND sh -c "kill $(cat '${dir}/relay.pid')") # never leave a relay running
  message(FATAL_ERROR "I285i: the relay did not start\n${log}")
endif()
set(port "${CMAKE_MATCH_1}")

function(get path out code)
  execute_process(COMMAND curl -s -o "${out}" -w "%{http_code}" "http://127.0.0.1:${port}${path}" OUTPUT_VARIABLE c TIMEOUT 30)
  set(${code} "${c}" PARENT_SCOPE)
endfunction()

get("/yt/aaaaaaaaaaa.mp3?key=${key}" "${dir}/a.mp3" c1)
get("/yt/sssssssssss.mp3?key=${key}&start=5" "${dir}/s.mp3" c2)
get("/etc/passwd?key=${key}" "${dir}/x" c3)
get("/yt/fffffffffff.mp3?key=${key}" "${dir}/f" c4)
get("/yt/aaaaaaaaaaa.mp3" "${dir}/x" c5)
get("/yt/aaaaaaaaaaa.mp3?key=wrong" "${dir}/x" c6)
get("/yt/search?key=${key}&q=chip+dream" "${dir}/search.txt" c7)
get("/yt/search?q=chip" "${dir}/x" c8)
get("/s/youtube/ddddddddddd.mp3?key=${key}" "${dir}/d.mp3" c9)
get("/s/youtube/e%65eeeeeeeee.mp3?key=${key}&start=7" "${dir}/e.mp3" c10)
get("/s/youtube/search?key=${key}&q=other+words" "${dir}/search2.txt" c11)
get("/s/nosuchsite/aaaaaaaaaaa.mp3?key=${key}" "${dir}/x" c12)
get("/s/local/aaaaaaaaaaa.mp3?key=${key}" "${dir}/x" c13)
get("/s/YouTube/aaaaaaaaaaa.mp3?key=${key}" "${dir}/x" c14)
get("/s/nosuchsite/search?key=${key}&q=x" "${dir}/x" c15)
execute_process(COMMAND sh -c "kill $(cat '${dir}/relay.pid')")
file(READ "${dir}/relay.log" log)

if(NOT c1 STREQUAL "200")
  message(FATAL_ERROR "I285i: play answered ${c1}\n${log}")
endif()
file(SHA256 "${dir}/a.mp3" got)
file(SHA256 "${SONG}" want)
if(NOT got STREQUAL want)
  message(FATAL_ERROR "I285i: the relayed bytes differ from the helper's output\n${log}")
endif()
file(READ "${dir}/argv.log" argv)
if(NOT "${argv}" MATCHES "-o\n-\naaaaaaaaaaa\n" OR NOT "${argv}" MATCHES "--download-sections\n\\*5-\n")
  message(FATAL_ERROR "I285i: helper argv lacks the play or the seek\n${argv}")
endif()
if(NOT c2 STREQUAL "200" OR NOT c3 STREQUAL "404" OR NOT c4 STREQUAL "502")
  message(FATAL_ERROR "I285i: seek=${c2} (want 200) bad path=${c3} (want 404) failing helper=${c4} (want 502)\n${log}")
endif()

if(NOT c5 STREQUAL "403" OR NOT c6 STREQUAL "403" OR NOT c8 STREQUAL "403")
  message(FATAL_ERROR "I285i: no key=${c5} wrong key=${c6} search without key=${c8} (want 403 each)\n${log}")
endif()
if(log MATCHES "${key}")
  message(FATAL_ERROR "I285i: the relay logged the key\n${log}")
endif()
file(READ "${dir}/search.txt" hits)
if(NOT c7 STREQUAL "200" OR NOT hits MATCHES "aaaaaaaaaaa\tChip Dream\tup_one\tYouTube\t\t10\n" OR NOT hits MATCHES "bbbbbbbbbbb\tSecond\tup_two\t")
  message(FATAL_ERROR "I285i: search answered ${c7}\n${hits}\n${log}")
endif()
if(NOT argv MATCHES "ytsearch25:chip dream\n")
  message(FATAL_ERROR "I285i: the search did not reach the helper\n${argv}")
endif()

file(SHA256 "${dir}/d.mp3" gotd)
if(NOT c9 STREQUAL "200" OR NOT gotd STREQUAL want)
  message(FATAL_ERROR "I285p-P8: /s/youtube play answered ${c9} or the bytes differ\n${log}")
endif()
file(READ "${dir}/argv.log" argv)
if(NOT argv MATCHES "-o\n-\neeeeeeeeeee\n" OR NOT c10 STREQUAL "200" OR NOT argv MATCHES "\\*7-\n")
  message(FATAL_ERROR "I285p-P8: encoded path or seek did not reach the helper (${c10})\n${argv}")
endif()
file(READ "${dir}/search2.txt" hits2)
if(NOT c11 STREQUAL "200" OR NOT hits2 MATCHES "aaaaaaaaaaa\tChip Dream\tup_one\tYouTube\t" OR NOT argv MATCHES "ytsearch25:other words\n")
  message(FATAL_ERROR "I285p-P8: /s/youtube/search answered ${c11}\n${hits2}\n${argv}")
endif()
if(NOT c12 STREQUAL "404" OR NOT c13 STREQUAL "404" OR NOT c14 STREQUAL "404" OR NOT c15 STREQUAL "404")
  message(FATAL_ERROR "I285p-P8: unknown source=${c12} non-streams source=${c13} bad id=${c14} unknown search=${c15} (want 404 each)\n${log}")
endif()

file(REMOVE_RECURSE "${dir}")
message(STATUS "youtube_relay_ok")
