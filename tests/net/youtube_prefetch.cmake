# Row I285m: the next queued YouTube song is resolved (yt-dlp started, stream parked) before the current one ends, once, and
# the parked helper is stopped when the next entry leaves the queue. Fake yt-dlp only, no network.
#  1. queue a, b with max_song_ms 20000 (end inside the 90 s lead): b's helper runs once, NEXT adopts it (prewarm_hits=1);
#  2. queue a, b with a silent b helper; QUEUE_REMOVE of b kills b's child (pid file).
# -DCLI=<selecta-cli> -DWORK=<scratch dir> -DSONG=<a .mod>
set(dir "${WORK}/yt-prefetch")
file(REMOVE_RECURSE "${dir}")
file(MAKE_DIRECTORY "${dir}/bin")
file(MAKE_DIRECTORY "${dir}/bin2")
set(ENV{SELECTA_CACHE_DIR} "${dir}/cache")
set(ENV{SELECTA_YTDLP_DIRS} "${dir}/none")
set(realpath "$ENV{PATH}")
# The video resolve (I285g-2, default on) adds a yt-dlp -g run per open; youtube-video covers it, so the audio prewarm is counted alone.

# 1. one prewarm, adopted by NEXT
file(WRITE "${dir}/bin/yt-dlp" "#!/bin/sh
for a in \"$@\"; do printf '%s\\n' \"$a\" >> \"${dir}/argv.log\"; done
cat '${SONG}'
")
file(CHMOD "${dir}/bin/yt-dlp" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
set(ENV{PATH} "${dir}/bin:${realpath}")
file(WRITE "${dir}/a.sel" "PREF_SET sources.youtube_video off\nOPTION max_song_ms 20000\nQUEUE_ADD https://youtu.be/aaaaaaaaaaa\nQUEUE_ADD https://youtu.be/bbbbbbbbbbb\nPLAY\n@render 4410\n@sleep 1500\n@render 4410\n@sleep 300\nNEXT\n@render 4410\n@sleep 300\nSTATUS\n")
execute_process(COMMAND "${CLI}" script "${dir}/a.sel" --db "${dir}/a.db" OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc TIMEOUT 60)
if(NOT rc EQUAL 0 OR NOT "${o}${e}" MATCHES "prewarm_hits=1")
  message(FATAL_ERROR "I285m: NEXT did not adopt the prewarmed stream rc=${rc}\n${o}${e}")
endif()
file(READ "${dir}/argv.log" argv)
# the id alone on a line is a stream run; the description fetch (I285j3) passes the watch URL and is not counted
string(REGEX MATCHALL "\nbbbbbbbbbbb\n" hits "${argv}")
list(LENGTH hits nhits)
if(NOT nhits EQUAL 1)
  message(FATAL_ERROR "I285m: expected one yt-dlp run for the next song, got ${nhits}\n${argv}\n${o}${e}")
endif()

# 2. removing the next entry stops its parked helper
file(WRITE "${dir}/bin2/yt-dlp" "#!/bin/sh
for a in \"$@\"; do last=\"$a\"; done
if [ \"$last\" = bbbbbbbbbbb ]; then echo $$ > '${dir}/child.pid'; sleep 30; fi
cat '${SONG}'
")
file(CHMOD "${dir}/bin2/yt-dlp" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
set(ENV{PATH} "${dir}/bin2:${realpath}")
file(WRITE "${dir}/b.sel" "PREF_SET sources.youtube_video off\nOPTION max_song_ms 20000\nQUEUE_ADD https://youtu.be/aaaaaaaaaaa\nQUEUE_ADD https://youtu.be/bbbbbbbbbbb\nPLAY\n@render 4410\n@sleep 1500\n@render 4410\n@queue\nQUEUE_REMOVE 2\n@render 4410\n@sleep 500\n")
execute_process(COMMAND "${CLI}" script "${dir}/b.sel" --db "${dir}/b.db" OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc TIMEOUT 60)
if(NOT EXISTS "${dir}/child.pid")
  message(FATAL_ERROR "I285m: the next song was never prewarmed\n${o}${e}")
endif()
file(READ "${dir}/child.pid" cpid)
string(STRIP "${cpid}" cpid)
execute_process(COMMAND kill -0 ${cpid} RESULT_VARIABLE alive OUTPUT_QUIET ERROR_QUIET)
if(alive EQUAL 0)
  execute_process(COMMAND kill ${cpid})
  message(FATAL_ERROR "I285m: yt-dlp child ${cpid} survived the removal of its queue entry\n${o}${e}")
endif()

file(REMOVE_RECURSE "${dir}")
message(STATUS "youtube_prefetch_ok")
