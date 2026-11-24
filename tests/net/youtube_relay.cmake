# Row I285i: `selecta-cli ytrelay` serves the youtube source's play pipe over HTTP for the Amiga.
#  1. GET /yt/<id>.mp3 answers 200 with the fake yt-dlp's bytes (the song), and the helper got `-o -` and the id;
#  2. ?start=5 reaches the pipe as `--download-sections *5-` (the same seek path as the Mac);
#  3. a bad path answers 404, a failing yt-dlp 502 (never an empty 200).
# -DCLI=<selecta-cli> -DWORK=<scratch dir> -DSONG=<a .mod>
set(dir "${WORK}/yt-relay")
file(REMOVE_RECURSE "${dir}")
file(MAKE_DIRECTORY "${dir}/bin")
set(ENV{SELECTA_CACHE_DIR} "${dir}/cache")
set(ENV{SELECTA_YTDLP_DIRS} "${dir}/none") # test hook: no ffmpeg step, the pipe's bytes pass through
set(ENV{PATH} "${dir}/bin:$ENV{PATH}")
string(RANDOM LENGTH 3 ALPHABET 0123456789 r)
math(EXPR port "20000 + ${r}")

file(WRITE "${dir}/bin/yt-dlp" "#!/bin/sh
for a in \"$@\"; do printf '%s\\n' \"$a\" >> \"${dir}/argv.log\"; done
case \"$*\" in *fffffffffff*) exit 1;; esac
cat '${SONG}'
")
file(CHMOD "${dir}/bin/yt-dlp" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)

# The relay runs until killed: start it in the background through sh, its pid in a file.
execute_process(COMMAND sh -c "'${CLI}' ytrelay --port ${port} > '${dir}/relay.log' 2>&1 & echo $! > '${dir}/relay.pid'")
execute_process(COMMAND sh -c "i=0; while [ $i -lt 50 ] && ! grep -q ytrelay_port '${dir}/relay.log'; do sleep 0.1; i=$((i+1)); done")

function(get path out code)
  execute_process(COMMAND curl -s -o "${out}" -w "%{http_code}" "http://127.0.0.1:${port}${path}" OUTPUT_VARIABLE c TIMEOUT 30)
  set(${code} "${c}" PARENT_SCOPE)
endfunction()

get("/yt/aaaaaaaaaaa.mp3" "${dir}/a.mp3" c1)
get("/yt/sssssssssss.mp3?start=5" "${dir}/s.mp3" c2)
get("/etc/passwd" "${dir}/x" c3)
get("/yt/fffffffffff.mp3" "${dir}/f" c4)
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

file(REMOVE_RECURSE "${dir}")
message(STATUS "youtube_relay_ok")
