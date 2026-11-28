# Row I285g-2: a YouTube song resolves its video URL through `yt-dlp -g` (pref sources.youtube_video) and the engine publishes it as
# song.video_url (STATUS line video_url=). Fake yt-dlp on PATH, no network:
#  1. pref on: the helper got -g, the avc1 height<=720 format and the id; STATUS shows video_url=;
#  2. a second OPEN and a SEEK of the same id spawn no second -g (cache);
#  3. pref off (set explicitly; the default is on since I285g-4): no -g run, no video_url;
#  4. -g failing: no video_url, the audio still plays; a second OPEN and a SEEK of that id spawn no second -g (YT-RESOLVE-CACHE);
#  5. a URL line that fills the 2048-byte buffer is rejected;
#  6. I285g-5: a slow -g (30 s) does not hold the audio open (no video_url yet at the first STATUS) and STOP kills it (its pid is gone
#     when the CLI exits). Load-proof: the 30 s bound is far above a loaded run (seen 14 s), and the kill is checked by pid, not by time.
#  7. YT-VIDEO-D4F7: an art track ("- Topic") swaps to the Music videos hit of the same title and length; a plain upload does not.
# -DCLI=<selecta-cli> -DWORK=<scratch dir> -DSONG=<a .mod>
set(dir "${WORK}/yt-video")
file(REMOVE_RECURSE "${dir}")
file(MAKE_DIRECTORY "${dir}/bin")
set(ENV{SELECTA_CACHE_DIR} "${dir}/cache")
set(ENV{SELECTA_YTDLP_DIRS} "${dir}/none")
set(ENV{SELECTA_YTMUSIC} "0")
set(realpath "$ENV{PATH}")

function(need what text pattern)
  if(NOT "${text}" MATCHES "${pattern}")
    message(FATAL_ERROR "I285g-2 ${what}: no match for '${pattern}'\n${text}")
  endif()
endfunction()

# MODE (file) picks what `-g` does: ok | fail | slow | long.
function(fake mode)
  file(WRITE "${dir}/mode" "${mode}")
  file(WRITE "${dir}/bin/yt-dlp" "#!/bin/sh
for a in \"$@\"; do printf '%s\\n' \"$a\" >> \"${dir}/argv.log\"; done
case \" $* \" in
  *\" -g \"*)
    case \"$(cat '${dir}/mode')\" in
      fail) exit 1;;
      slow) echo $$ > '${dir}/slow.pid'; sleep 30; : > '${dir}/survived'; echo 'https://rr1.example/videoplayback?id=slow'; exit 0;;
      long) i=0; printf 'https://rr1.example/'; while [ $i -lt 2100 ]; do printf 'x'; i=$((i+1)); done; echo; exit 0;;
      *) echo 'https://rr1.example/videoplayback?id=vid&itag=136'; echo 'https://rr1.example/videoplayback?id=aud&itag=251'; exit 0;;
    esac;;
esac
dd if='${SONG}' 2>/dev/null
")
  file(CHMOD "${dir}/bin/yt-dlp" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
endfunction()
set(ENV{PATH} "${dir}/bin:${realpath}")

function(run name script)
  file(REMOVE "${dir}/argv.log")
  file(WRITE "${dir}/${name}.sel" "${script}")
  execute_process(COMMAND "${CLI}" script "${dir}/${name}.sel" --db "${dir}/${name}.db" OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc TIMEOUT 60)
  if(NOT rc EQUAL 0 OR "${o}${e}" MATCHES "open_failed|http_status")
    message(FATAL_ERROR "I285g-2 ${name}: the script failed rc=${rc}\n${o}${e}")
  endif()
  set(out "${o}${e}" PARENT_SCOPE)
  if(EXISTS "${dir}/argv.log")
    file(READ "${dir}/argv.log" a)
  else()
    set(a "")
  endif()
  set(argv "\n${a}" PARENT_SCOPE)
endfunction()

# 1 + 2: pref on, the same id opened twice
fake(ok)
run(on "PREF_SET sources.youtube_video on\nOPEN https://youtu.be/vvvvvvvvvvv\nPLAY\n@render 4410\n@sleep 500\nSTATUS\nOPEN https://youtu.be/vvvvvvvvvvv\nPLAY\n@render 4410\n@sleep 500\nSTATUS\nSEEK 5400\n@render 4410\n@sleep 500\n@sleep 4000\nSTATUS\n@sleep 100\n")
need("video line" "${out}" "video_url=https://rr1.example/videoplayback\\?id=vid&itag=136")
if("${out}" MATCHES "id=aud")
  message(FATAL_ERROR "I285g-2: the audio URL (second -g line) leaked into video_url\n${out}")
endif()
need("-g argv" "${argv}" "\n-g\n")
need("format argv" "${argv}" "bestvideo\\[vcodec\\^=avc1\\]\\[height<=720\\]")
need("id argv" "${argv}" "vvvvvvvvvvv")
string(REGEX MATCHALL "\n-g\n" hits "${argv}")
list(LENGTH hits nhits)
if(NOT nhits EQUAL 1)
  message(FATAL_ERROR "I285g-2: expected one -g run for two OPENs and a SEEK of one id (cache), got ${nhits}\n${argv}")
endif()

# 3: pref off
fake(ok)
run(off "PREF_SET sources.youtube_video off\nOPEN https://youtu.be/ooooooooooo\nPLAY\n@render 4410\nSTATUS\n@sleep 100\n")
if("${out}" MATCHES "video_url=" OR "${argv}" MATCHES "\n-g\n")
  message(FATAL_ERROR "I285g-2: pref off still resolved a video\n${out}\n${argv}")
endif()

# 4: -g fails
fake(fail)
run(fail "PREF_SET sources.youtube_video on\nOPEN https://youtu.be/fffffffffff\nPLAY\n@render 4410\n@sleep 500\nSTATUS\nOPEN https://youtu.be/fffffffffff\nPLAY\n@render 4410\n@sleep 500\nSEEK 5400\n@render 4410\n@sleep 500\nSTATUS\n@sleep 100\n")
need("failed -g ran" "${argv}" "\n-g\n")
string(REGEX MATCHALL "\n-g\n" hits "${argv}")
list(LENGTH hits nhits)
if(NOT nhits EQUAL 1)
  message(FATAL_ERROR "YT-RESOLVE-CACHE: a failed -g reran on a later OPEN or SEEK of the same id: ${nhits} runs\n${argv}")
endif()
need("audio plays" "${out}" "state=playing")
if("${out}" MATCHES "video_url=")
  message(FATAL_ERROR "I285g-2: a failed -g gave a video_url\n${out}")
endif()

# 5: over-long line
fake(long)
run(long "PREF_SET sources.youtube_video on\nOPEN https://youtu.be/lllllllllll\nPLAY\n@render 4410\n@sleep 500\nSTATUS\n@sleep 100\n")
if("${out}" MATCHES "video_url=")
  message(FATAL_ERROR "I285g-2: a line past the buffer was accepted\n${out}")
endif()

# 6 (I285g-5): a 30 s -g runs beside the audio: OPEN + PLAY return at once, STOP kills the helper's process group
fake(slow)
file(REMOVE "${dir}/survived" "${dir}/slow.pid")
string(TIMESTAMP t0 "%s")
run(slow "PREF_SET sources.youtube_video on\nOPEN https://youtu.be/sssssssssss\nPLAY\n@render 4410\n@sleep 5000\nSTATUS\nSTOP\n@sleep 100\n")
string(TIMESTAMP t1 "%s")
math(EXPR took "${t1} - ${t0}")
need("slow audio plays" "${out}" "state=playing")
# CTFIX-D4F7: 1.5 s before STOP was too short on a loaded machine: the lookup thread had not forked yet, STOP's cancel made it give up
# (by design), and no -g ran at all. 5 s keeps the 30 s bound meaningful (5 s + a loaded run's 14 s stays under 30 s).
# under load STOP can land while the helper still logs its argv (killed before "-g"): slow.pid also proves the -g branch ran
if(NOT EXISTS "${dir}/slow.pid")
  need("slow -g ran" "${argv}" "\n-g\n")
endif()
if(took GREATER_EQUAL 30)
  message(FATAL_ERROR "I285g-5: OPEN waited on the video lookup (${took} s for a run with a 30 s -g)\n${out}")
endif()
if(EXISTS "${dir}/slow.pid")
  file(STRINGS "${dir}/slow.pid" spid LIMIT_COUNT 1)
  # a killed helper whose sh parent died is an orphan zombie until launchd reaps it (seconds under load): a survivor sleeps 30 s
  foreach(try RANGE 5)
    execute_process(COMMAND kill -0 "${spid}" RESULT_VARIABLE alive OUTPUT_QUIET ERROR_QUIET)
    if(NOT alive EQUAL 0)
      break()
    endif()
    execute_process(COMMAND sleep 1)
  endforeach()
endif()
if(EXISTS "${dir}/survived" OR (DEFINED alive AND alive EQUAL 0))
  message(FATAL_ERROR "I285g-5: STOP did not kill the yt-dlp -g helper (it ran to the end)")
endif()

# 7 (YT-VIDEO-D4F7): a YouTube Music song hit is the art track ("- Topic" channel, square cover picture). Its -O meta line sends a
# Music videos search (fake curl, videos filter) for "artist track"; the hit with that title and a length within 20 s wins over a
# same-title hit of another length, and its picture becomes video_url. A plain upload (no " - Topic") sends no search.
file(WRITE "${dir}/bin/yt-dlp" "#!/bin/sh
for a in \"$@\"; do printf '%s\\n' \"$a\" >> \"${dir}/argv.log\"; done
case \" $* \" in *\" -g \"*) case \" $* \" in
  *aaaaaaaaaaa*) printf 'Daltone - Topic\\tDaltone\\tDu har ingen aning\\t228\\n'; echo 'https://rr1.example/videoplayback?id=atv'; exit 0;;
  *mmmmmmmmmmm*) printf 'DaltoneMusic\\tNA\\tNA\\t233\\n'; echo 'https://rr1.example/videoplayback?id=omv'; exit 0;;
  *ddddddddddd*) echo 'https://rr1.example/videoplayback?id=decoy'; exit 0;;
  *ppppppppppp*) printf 'Some Uploader\\tNA\\tNA\\t200\\n'; echo 'https://rr1.example/videoplayback?id=plain'; exit 0;;
esac;; esac # only -g lookups answer by id; the audio download falls through to the song bytes
dd if='${SONG}' 2>/dev/null
")
set(row "{\"musicResponsiveListItemRenderer\":{\"playlistItemData\":{\"videoId\":\"@ID@\"},\"flexColumns\":[{\"text\":{\"runs\":[{\"text\":\"Daltone - Du har ingen aning (med Roffe Ruff)\"}]}},{\"text\":{\"runs\":[{\"text\":\"DaltoneMusic\"},{\"text\":\" \\u2022 \"},{\"text\":\"161K views\"},{\"text\":\" \\u2022 \"},{\"text\":\"@LEN@\"}]}}],\"menu\":{}}}")
string(REPLACE "@ID@" "ddddddddddd" decoy "${row}")
string(REPLACE "@LEN@" "9:59" decoy "${decoy}")
string(REPLACE "@ID@" "mmmmmmmmmmm" omv "${row}")
string(REPLACE "@LEN@" "3:53" omv "${omv}")
file(WRITE "${dir}/videos.json" "{\"contents\":[${decoy},${omv}]}")
file(WRITE "${dir}/bin/curl" "#!/bin/sh
for a in \"$@\"; do printf '%s\\n' \"$a\" >> \"${dir}/curl.log\"; done
cat '${dir}/videos.json'
")
file(CHMOD "${dir}/bin/yt-dlp" "${dir}/bin/curl" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
set(ENV{SELECTA_YTMUSIC} "1")
file(REMOVE "${dir}/curl.log")
# STATUS prints the state the last pump published; the video lookup is taken by that pump, so the second STATUS shows it.
run(atv "PREF_SET sources.youtube_video on\nOPEN https://youtu.be/aaaaaaaaaaa\nPLAY\n@render 4410\n@sleep 500\n@sleep 3000\nSTATUS\nSTATUS\n@sleep 100\n")
need("art track maps to the music video" "${out}" "video_url=https://rr1.example/videoplayback\\?id=omv")
need("meta template" "${argv}" "%\\(channel\\)s")
file(READ "${dir}/curl.log" curl)
need("videos filter" "${curl}" "EgWKAQIQAWoMEA4QChADEAQQCRAF")
need("search query" "${curl}" "Daltone Du har ingen aning")
if("${argv}" MATCHES "ddddddddddd")
  message(FATAL_ERROR "YT-VIDEO-D4F7: the same-title hit of another length was taken\n${argv}")
endif()
file(REMOVE "${dir}/curl.log")
run(plain "PREF_SET sources.youtube_video on\nOPEN https://youtu.be/ppppppppppp\nPLAY\n@render 4410\n@sleep 500\n@sleep 3000\nSTATUS\nSTATUS\n@sleep 100\n")
need("plain upload keeps its own video" "${out}" "video_url=https://rr1.example/videoplayback\\?id=plain")
if(EXISTS "${dir}/curl.log")
  file(READ "${dir}/curl.log" curl)
  if("${curl}" MATCHES "EgWKAQIQAWoMEA4QChADEAQQCRAF")
    message(FATAL_ERROR "YT-VIDEO-D4F7: a plain upload sent a Music videos search\n${curl}")
  endif()
endif()
set(ENV{SELECTA_YTMUSIC} "0")

file(REMOVE_RECURSE "${dir}")
message(STATUS "youtube_video_ok")
