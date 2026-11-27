# Row I285h: a YouTube song plays through yt-dlp's stdout (a `pipe:` live source), never through a Selecta HTTP request.
#  1. a slow fake yt-dlp (a real song in chunks, 0.3 s apart): the OPEN plays it to the end (sel_live drained on the read thread);
#     the helper got `-o -` and the video id;
#  2. a STOP while the fake yt-dlp sits silent kills its child (pid file), and the OPEN returns at once;
#  3. a failing yt-dlp (exit 1) gives the helper-failed text, not an HTTP status (no 403).
#  5. (I285o3) the first play writes the info JSON; the engine shows its chapters and CHAPTER_NEXT seeks to chapter 2.
# -DCLI=<selecta-cli> -DWORK=<scratch dir> -DSONG=<a .mod>
set(dir "${WORK}/yt-pipe")
file(REMOVE_RECURSE "${dir}")
file(MAKE_DIRECTORY "${dir}/bin")
file(MAKE_DIRECTORY "${dir}/bin2")
file(MAKE_DIRECTORY "${dir}/bin3")
set(ENV{SELECTA_CACHE_DIR} "${dir}/cache")
set(ENV{SELECTA_YTDLP_DIRS} "${dir}/none")
set(realpath "$ENV{PATH}")

function(need what text pattern)
  if(NOT "${text}" MATCHES "${pattern}")
    message(FATAL_ERROR "I285h ${what}: no match for '${pattern}'\n${text}")
  endif()
endfunction()

# 1. slow serve
file(WRITE "${dir}/bin/yt-dlp" "#!/bin/sh
for a in \"$@\"; do printf '%s\\n' \"$a\" >> \"${dir}/argv.log\"; done
i=0
while [ $i -lt 4 ]; do
  dd if='${SONG}' bs=1600 skip=$i count=1 2>/dev/null
  i=$((i+1)); sleep 0.3
done
dd if='${SONG}' bs=1600 skip=4 2>/dev/null
")
file(CHMOD "${dir}/bin/yt-dlp" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
set(ENV{PATH} "${dir}/bin:${realpath}")
file(WRITE "${dir}/a.sel" "OPEN https://youtu.be/aaaaaaaaaaa\nPLAY\n@render 4410\n@sleep 100\n")
execute_process(COMMAND "${CLI}" script "${dir}/a.sel" --db "${dir}/a.db" OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc TIMEOUT 60)
message(STATUS "${o}${e}")
if(NOT rc EQUAL 0 OR "${o}${e}" MATCHES "open_failed|http_status")
  message(FATAL_ERROR "I285h: the slow pipe did not play rc=${rc}\n${o}${e}")
endif()
file(READ "${dir}/argv.log" argv)
need("helper argv" "${argv}" "-o\n-\naaaaaaaaaaa\n")
if("${argv}" MATCHES "cookies")
  message(FATAL_ERROR "I285q: the default (none) passed --cookies-from-browser\n${argv}")
endif()

# I285l: a SEEK restarts the pipe at the target second: the second yt-dlp run gets `--download-sections *5-`, the first (the OPEN) none.
file(REMOVE "${dir}/argv.log")
file(WRITE "${dir}/s.sel" "OPEN https://youtu.be/sssssssssss\nPLAY\n@render 4410\nSEEK 5400\n@render 4410\n@sleep 100\n")
execute_process(COMMAND "${CLI}" script "${dir}/s.sel" --db "${dir}/s.db" OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc TIMEOUT 60)
file(READ "${dir}/argv.log" argv)
need("seek argv" "${argv}" "--download-sections\n\\*5-\n")
string(REGEX MATCHALL "--download-sections" hits "${argv}")
list(LENGTH hits nhits)
if(NOT nhits EQUAL 1)
  message(FATAL_ERROR "I285l: expected one --download-sections (the seek only), got ${nhits}\n${argv}\n${o}${e}")
endif()

set(ENV{SELECTA_YTMUSIC} "0") # I285j: search goes through yt-dlp so the login flag is seen on search too
# I285q: pref sources.youtube_login adds --cookies-from-browser <browser> to the play pipe and the search; a name outside the
# fixed list (a shell injection try) is ignored.
# The video resolve (I285g-2, default on) is a third yt-dlp run with the same flag; youtube-video covers it, so it is off here.
foreach(case chrome:yes safari:yes none:no "x;touch\$HOME/pwn:no" evil:no)
  string(REPLACE ":" ";" parts "${case}")
  list(GET parts 0 browser)
  list(GET parts 1 want)
  file(REMOVE "${dir}/argv.log")
  file(WRITE "${dir}/l.sel" "PREF_SET sources.youtube_video off\nPREF_SET sources.youtube_login ${browser}\nOPEN https://youtu.be/lllllllllll\nPLAY\n@render 4410\n@sleep 100\nSOURCE_SEARCH youtube q\n@search_wait\n")
  execute_process(COMMAND "${CLI}" script "${dir}/l.sel" --db "${dir}/l.db" OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc TIMEOUT 60)
  file(READ "${dir}/argv.log" argv)
  if(want STREQUAL "yes")
    need("login ${browser} argv" "${argv}" "--cookies-from-browser\n${browser}\n")
    string(REGEX MATCHALL "--cookies-from-browser" hits "${argv}")
    list(LENGTH hits nhits)
    if(NOT nhits EQUAL 2)
      message(FATAL_ERROR "I285q: expected the flag on play and search, got ${nhits}\n${argv}")
    endif()
  elseif("${argv}" MATCHES "cookies")
    message(FATAL_ERROR "I285q: login '${browser}' reached yt-dlp\n${argv}")
  endif()
endforeach()

# 2. STOP kills the child. OPEN returns before the pipe child starts, so the script sleeps past the 3 s STOP; a 500 ms sleep
# exited first and the pid file was missing whenever the child started late (ctest -j load).
file(WRITE "${dir}/bin2/yt-dlp" "#!/bin/sh
echo $$ > '${dir}/child.pid'
sleep 30
")
file(CHMOD "${dir}/bin2/yt-dlp" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
set(ENV{PATH} "${dir}/bin2:${realpath}")
file(WRITE "${dir}/b.sel" "PREF_SET sources.youtube_video off\n@stop_after 3000\n@timed OPEN https://youtu.be/bbbbbbbbbbb\n@sleep 3500\n")
execute_process(COMMAND "${CLI}" script "${dir}/b.sel" --db "${dir}/b.db" OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc TIMEOUT 20)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "I285h: the STOP did not end the silent helper in time rc=${rc}\n${o}${e}")
endif()
file(READ "${dir}/child.pid" cpid)
string(STRIP "${cpid}" cpid)
execute_process(COMMAND sleep 1)
execute_process(COMMAND kill -0 ${cpid} RESULT_VARIABLE alive OUTPUT_QUIET ERROR_QUIET)
if(alive EQUAL 0)
  execute_process(COMMAND kill ${cpid})
  message(FATAL_ERROR "I285h: yt-dlp child ${cpid} survived the STOP")
endif()

# 3. failing helper
file(WRITE "${dir}/bin3/yt-dlp" "#!/bin/sh\nexit 1\n")
file(CHMOD "${dir}/bin3/yt-dlp" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
set(ENV{PATH} "${dir}/bin3:${realpath}")
file(WRITE "${dir}/c.sel" "OPEN https://youtu.be/ccccccccccc\n@sleep 500\n")
execute_process(COMMAND "${CLI}" script "${dir}/c.sel" --db "${dir}/c.db" OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc TIMEOUT 60)
need("failure text" "${o}${e}" "download helper failed")
if("${o}${e}" MATCHES "403|http_status")
  message(FATAL_ERROR "I285h: a helper failure reads as an HTTP status\n${o}${e}")
endif()

# 5. I285o3 chapters (design 2026-11-24-i285o section 7): the first play passes --write-info-json -o infojson:<spool>/<name>; the fake
#    writes the fixture there before the audio (as yt-dlp does, 175-430 ms ahead). The engine reads its 7 chapters (stats
#    yt_chapters, the state names chapter 1), and CHAPTER_NEXT is a seek to chapter 2 (314 s): no info JSON flags on that run.
file(MAKE_DIRECTORY "${dir}/bin5")
file(MAKE_DIRECTORY "${dir}/tmp5")
# One argv file per run: the I285j3 description fetch runs beside the chapter seek, and shared per-arg appends interleave.
file(REMOVE_RECURSE "${dir}/argv5")
file(MAKE_DIRECTORY "${dir}/argv5")
file(WRITE "${dir}/bin5/yt-dlp" "#!/bin/sh
printf '%s\\n' \"$@\" RUN > \"${dir}/argv5/$$\"
for a in \"$@\"; do case \"$a\" in infojson:*) cp '${CMAKE_CURRENT_LIST_DIR}/../fixtures/youtube/chapters-info.json' \"\${a#infojson:}.info.json\";; esac; done
cat '${SONG}'
")
file(CHMOD "${dir}/bin5/yt-dlp" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
set(ENV{PATH} "${dir}/bin5:${realpath}")
set(ENV{TMPDIR} "${dir}/tmp5") # the spool (and its info JSON) stays inside the test dir
file(WRITE "${dir}/ch.sel" "OPEN https://youtu.be/fje24b_ciM0\nPLAY\n@render 4410\n@sleep 300\n@chapters\nSTATUS\nCHAPTER_NEXT\n@render 4410\n@sleep 100\n")
execute_process(COMMAND "${CLI}" script "${dir}/ch.sel" --db "${dir}/ch.db" OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc TIMEOUT 60)
need("chapters state" "${o}${e}" "CHAPTERS yt_chapters=7 chapter_count=7 chapter_index=0 title=Parc Ranger\n")
# I285-finish-2: the FLAC pipe has no tags; title, uploader and length come from the info JSON, not the youtube:<id> path.
# Decoder tags win (engine.c): this fake streams a .mod titled "seleambient", so its title stays and the uploader fills the empty author.
need("decoder title wins" "${o}${e}" "RESULT \"title=seleambient ")
need("extras uploader" "${o}${e}" "RESULT \"composer=Free To Use\"")
need("extras duration" "${o}${e}" "RESULT \"duration_ms=1862000\"")
file(GLOB runs "${dir}/argv5/*")
set(argv "")
foreach(r IN LISTS runs)
  file(READ "${r}" one)
  string(APPEND argv "${one}")
endforeach()
need("first play info json" "${argv}" "--write-info-json\n-o\ninfojson:[^\n]*/youtube-[^\n]*\n")
need("chapter seek argv" "${argv}" "--download-sections\n\\*314-\n")
string(REGEX MATCHALL "--write-info-json" hits "${argv}")
list(LENGTH hits nhits)
if(NOT nhits EQUAL 1)
  message(FATAL_ERROR "I285o3: expected --write-info-json on the first play only, got ${nhits}\n${argv}\n${o}${e}")
endif()
unset(ENV{TMPDIR})

# 6. YOUTUBE SLOW START (design 2026-11-23-i285g-youtube-video section 11): a python yt-dlp (shebang names python) gets the
#    persistent resolver of the shared yt-dlp layer. The first play may run one-shot while the resolver imports; a later play in
#    the same app goes through the resolver's socket with the same argv (info JSON included). The resolver exits by itself once
#    the app is gone (owner pid check every 5 s).
file(MAKE_DIRECTORY "${dir}/bin6/yt_dlp")
file(MAKE_DIRECTORY "${dir}/tmp6")
file(WRITE "${dir}/bin6/yt_dlp/__init__.py" "import sys
def main(argv, via='resolver'):
    with open('${dir}/argv6.log', 'a') as f:
        f.write(via + ' ' + ' '.join(argv) + '\\n')
    with open('${SONG}', 'rb') as s:
        sys.stdout.buffer.write(s.read())
    sys.stdout.buffer.flush()
")
file(WRITE "${dir}/bin6/yt-dlp" "#!/usr/bin/env python3
import sys, yt_dlp
yt_dlp.main(sys.argv[1:], 'oneshot')
")
file(CHMOD "${dir}/bin6/yt-dlp" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
set(ENV{PATH} "${dir}/bin6:${realpath}")
set(ENV{TMPDIR} "${dir}/tmp6")
file(WRITE "${dir}/r.sel" "OPEN https://youtu.be/rrrrrrrrrr1\nPLAY\n@render 4410\n@sleep 3000\nOPEN https://youtu.be/rrrrrrrrrr2\nPLAY\n@render 4410\n@sleep 100\n")
execute_process(COMMAND "${CLI}" script "${dir}/r.sel" --db "${dir}/r.db" OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc TIMEOUT 60)
unset(ENV{TMPDIR})
if(NOT rc EQUAL 0 OR "${o}${e}" MATCHES "open_failed|http_status")
  message(FATAL_ERROR "YOUTUBE SLOW START: python helper plays failed rc=${rc}\n${o}${e}")
endif()
file(READ "${dir}/argv6.log" argv)
need("resolver play" "${argv}" "resolver --no-warnings --socket-timeout 15 -f bestaudio\\[ext=webm\\]/bestaudio --no-playlist --write-info-json -o infojson:/[^ ]*/youtube-[0-9a-f]+ -o - rrrrrrrrrr2\n")
execute_process(COMMAND sleep 7)
execute_process(COMMAND pgrep -f "${dir}/bin6/yt-dlp" OUTPUT_VARIABLE left RESULT_VARIABLE none)
if(none EQUAL 0)
  execute_process(COMMAND pkill -f "${dir}/bin6/yt-dlp")
  message(FATAL_ERROR "YOUTUBE SLOW START: resolver outlived the app: ${left}")
endif()

# YT-SEEK-D4F7: a yt-dlp search hit carries its duration, so the song it plays has a length and the seek bar works
file(MAKE_DIRECTORY "${dir}/bin7")
file(WRITE "${dir}/bin7/yt-dlp" "#!/bin/sh
case \"$*\" in *dump-single-json*) printf '{\"entries\":[{\"id\":\"ddddddddd01\",\"title\":\"Song One\",\"uploader\":\"A\",\"duration\":300},{\"id\":\"ddddddddd02\",\"title\":\"Song Two\",\"uploader\":\"B\",\"duration\":240},{\"id\":\"ddddddddd03\",\"title\":\"Song Three\",\"uploader\":\"C\",\"duration\":180}]}\\n'; exit 0;; esac
cat '${SONG}'
")
file(CHMOD "${dir}/bin7/yt-dlp" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
set(ENV{PATH} "${dir}/bin7:${realpath}")
set(ENV{SELECTA_YTMUSIC} "0")
file(WRITE "${dir}/d.sel" "PREF_SET sources.youtube_video off\nSOURCE_SEARCH youtube q\n@search_wait\n")
execute_process(COMMAND "${CLI}" script "${dir}/d.sel" --db "${dir}/d.db" OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc TIMEOUT 60)
need("search hit duration" "${o}" "SRC_DURATION=300")
need("second hit duration" "${o}" "SRC_DURATION=240")
# YT-SEEK-QUEUE-D4F7: the second and third queued hits keep their length too (before: only the one hit_len remembered had one)
file(WRITE "${dir}/q.sel" "PREF_SET sources.youtube_video off\nSOURCE_SEARCH youtube q\n@search_wait\nQUEUE_ADD youtube:ddddddddd01\nQUEUE_ADD youtube:ddddddddd02\nQUEUE_ADD youtube:ddddddddd03\nPLAY\n@render 4410\n@sleep 300\nSTATUS\nNEXT\n@render 4410\n@sleep 300\nSTATUS\nNEXT\n@render 4410\n@sleep 300\nSTATUS\n")
execute_process(COMMAND "${CLI}" script "${dir}/q.sel" --db "${dir}/q.db" OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc TIMEOUT 60)
need("first queued hit length" "${o}${e}" "RESULT \"duration_ms=300000\"")
need("second queued hit length" "${o}${e}" "RESULT \"duration_ms=240000\"")
need("third queued hit length" "${o}${e}" "RESULT \"duration_ms=180000\"")
unset(ENV{SELECTA_YTMUSIC})

file(REMOVE_RECURSE "${dir}")
message(STATUS "youtube_pipe_ok")
