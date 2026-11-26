# Row I285n: SOURCE_SAVE youtube:<id> <dir> saves the song yt-dlp serves into <dir> as a local file (record sink of the
# live download, renamed after its magic) and scans <dir>, so the song becomes a normal library row. Hermetic: a fake
# yt-dlp on PATH serves a local .mod, no network. A failing yt-dlp leaves no file and reports save_failed.
# -DCLI=<selecta-cli> -DWORK=<scratch dir> -DSONG=<a .mod>
set(dir "${WORK}/yt-save")
file(REMOVE_RECURSE "${dir}")
file(MAKE_DIRECTORY "${dir}/bin")
file(MAKE_DIRECTORY "${dir}/bin2")
set(ENV{SELECTA_CACHE_DIR} "${dir}/cache")
set(ENV{SELECTA_YTDLP_DIRS} "${dir}/none")
set(ENV{SELECTA_NET_ALLOW} "127.0.0.1")
set(realpath "$ENV{PATH}")

# 1. a working helper: the file lands with the song's bytes and the .mod extension, and no error is reported.
file(WRITE "${dir}/bin/yt-dlp" "#!/bin/sh\ncat '${SONG}'\n")
file(CHMOD "${dir}/bin/yt-dlp" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
set(ENV{PATH} "${dir}/bin:${realpath}")
file(WRITE "${dir}/a.sel" "SOURCE_SAVE youtube:aaaaaaaaaaa ${dir}/lib\n@sleep 3000\n")
execute_process(COMMAND "${CLI}" script "${dir}/a.sel" --db "${dir}/a.db" OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc TIMEOUT 60)
message(STATUS "${o}${e}")
if("${o}${e}" MATCHES "save_failed|not_a_stream|library_busy")
  message(FATAL_ERROR "I285n: the save reported an error rc=${rc}\n${o}${e}")
endif()
if(NOT EXISTS "${dir}/lib/aaaaaaaaaaa.mod" OR EXISTS "${dir}/lib/aaaaaaaaaaa.part")
  file(GLOB got "${dir}/lib/*")
  message(FATAL_ERROR "I285n: no saved file lib/aaaaaaaaaaa.mod (got: ${got})\n${o}${e}")
endif()
file(SIZE "${SONG}" want)
file(SIZE "${dir}/lib/aaaaaaaaaaa.mod" have)
if(NOT have EQUAL want)
  message(FATAL_ERROR "I285n: saved ${have} bytes, the song has ${want}")
endif()

# 2. a failing helper: no file is left behind and the error is reported.
file(WRITE "${dir}/bin2/yt-dlp" "#!/bin/sh\nexit 1\n")
file(CHMOD "${dir}/bin2/yt-dlp" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
set(ENV{PATH} "${dir}/bin2:${realpath}")
file(WRITE "${dir}/b.sel" "SOURCE_SAVE youtube:bbbbbbbbbbb ${dir}/lib\n@sleep 3000\n")
execute_process(COMMAND "${CLI}" script "${dir}/b.sel" --db "${dir}/b.db" OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc TIMEOUT 60)
file(GLOB left "${dir}/lib/bbbbbbbbbbb*")
if(left)
  message(FATAL_ERROR "I285n: a failed save left ${left}")
endif()
if(NOT "${o}${e}" MATCHES "save_failed")
  message(FATAL_ERROR "I285n: a failed save did not report save_failed\n${o}${e}")
endif()

set(ENV{PATH} "${realpath}")
message("youtube_save_ok")
